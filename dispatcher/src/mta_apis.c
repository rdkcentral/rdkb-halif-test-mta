/*
 * If not stated otherwise in this file or this component's LICENSE file the
 * following copyright and licenses apply:
 *
 * Copyright 2026 RDK Management
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#define _POSIX_C_SOURCE 200809L
#include "mta_apis.h"
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
/* Native headers define short type macros; include after system headers. */
#include <mta_hal.h>

/* Typed HAL objects stay here; only bounded text crosses IPC. */
#define BAD_ARGS (-3)
#define CONTRACT_ERROR (-5)
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
#define ARG_COUNT 24
typedef struct { char key[80], value[512]; int kind; } argument;
typedef struct api_args { argument args[ARG_COUNT]; size_t count; } inputs;
typedef struct { char *data; size_t size, used; int bad; } output;

static void put(output *o, const char *fmt, ...)
{
    int n;
    va_list ap;
    if (o->bad) return;
    va_start(ap, fmt);
    n = vsnprintf(o->data + o->used, o->size - o->used, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= o->size - o->used) o->bad = 1;
    else o->used += (size_t)n;
}

static void quote(output *o, const char *s, size_t capacity)
{
    size_t i;
    put(o, "\"");
    for (i = 0; i < capacity && s[i]; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '"' || c == '\\') put(o, "\\%c", c);
        else if (c < 32 || c >= 127) put(o, "\\u%04x", c);
        else put(o, "%c", c);
    }
    put(o, "\"");
}

static const argument *arg(const inputs *in, const char *key)
{
    size_t i;
    for (i = 0; i < in->count; i++)
        if (!strcmp(in->args[i].key, key)) return &in->args[i];
    return NULL;
}

static int number(const inputs *in, const char *key, long long fallback, long long *v)
{
    const argument *a = arg(in, key);
    char *end;
    if (!a) { *v = fallback; return 0; }
    if (a->kind != 0) return -1;
    errno = 0;
    *v = strtoll(a->value, &end, 10);
    return errno || *end ? -1 : 0;
}

static int flag(const inputs *in, const char *key)
{
    long long n;
    if (number(in, key, 0, &n) || (n != 0 && n != 1)) return -1;
    return (int)n;
}

static int index_value(const inputs *in, const char *key, ULONG *v)
{
    const argument *a = arg(in, key);
    char *end;
    if (!a) return -1;
    if (a->kind == 1 && !strcmp(a->value, "ULONG_MAX")) {
        *v = ULONG_MAX;
        return 0;
    }
    if (a->kind != 0 || a->value[0] == '-') return -1;
    errno = 0;
    *v = strtoul(a->value, &end, 10);
    return errno || *end ? -1 : 0;
}

static int enabled(const char *name)
{
    const char *s = getenv(name);
    return s && !strcmp(s, "1");
}

static int error(output *o, const char *kind, const char *message)
{
    o->used = 0;
    o->bad = 0;
    put(o, "status: -1\nerror_kind: %s\nerror: %s\n", kind, message);
    return !strcmp(kind, "input") || !strcmp(kind, "safety")
        ? VL_INVALID_REQUEST : VL_HAL_ERROR;
}

/* Adapter failures are distinct from an observed native RETURN_ERR. */
static int adapter_error(char *out, size_t cap, const char *message)
{
    snprintf(out, cap, "error_kind: contract\nerror: %s\n", message);
    return CONTRACT_ERROR;
}

static int complete(output *o, int rc)
{
    return o->bad ? adapter_error(o->data, o->size, "HAL output exceeds response limit") : rc;
}

/* ------------------------------------------------------------------ */
/* Text helpers: native structure serialization                        */
/* ------------------------------------------------------------------ */

#define N(o,p,f) put(o, "\"%s\":%lu,", #f, (ULONG)(p)->f)
#define S(o,p,f) do { put(o, "\"%s\":", #f); quote(o,(p)->f,sizeof((p)->f)); put(o,","); } while (0)
#define IP(o,p,f) put(o, "\"%s\":\"%u.%u.%u.%u\",", #f, (p)->f.Dot[0],(p)->f.Dot[1],(p)->f.Dot[2],(p)->f.Dot[3])
#define END(o) put(o, "\"_complete\":1}")

static void dhcp(output *o, const MTAMGMT_MTA_DHCP_INFO *p)
{
    put(o,"{"); IP(o,p,IPAddress); S(o,p,BootFileName); S(o,p,FQDN);
    IP(o,p,SubnetMask); IP(o,p,Gateway); N(o,p,LeaseTimeRemaining);
    S(o,p,RebindTimeRemaining); S(o,p,RenewTimeRemaining); IP(o,p,PrimaryDNS); IP(o,p,SecondaryDNS);
    S(o,p,DHCPOption3); S(o,p,DHCPOption6); S(o,p,DHCPOption7); S(o,p,DHCPOption8);
    S(o,p,PCVersion); S(o,p,MACAddress); IP(o,p,PrimaryDHCPServer); IP(o,p,SecondaryDHCPServer); END(o);
}

static void dhcp6(output *o, const MTAMGMT_MTA_DHCPv6_INFO *p)
{
    put(o,"{"); S(o,p,IPV6Address); S(o,p,BootFileName); S(o,p,FQDN); S(o,p,Prefix); S(o,p,Gateway);
    N(o,p,LeaseTimeRemaining); S(o,p,RebindTimeRemaining); S(o,p,RenewTimeRemaining);
    S(o,p,PrimaryDNS); S(o,p,SecondaryDNS); S(o,p,DHCPOption3); S(o,p,DHCPOption6); S(o,p,DHCPOption7);
    S(o,p,DHCPOption8); S(o,p,PCVersion); S(o,p,MACAddress);
    S(o,p,PrimaryDHCPv6Server); S(o,p,SecondaryDHCPv6Server); END(o);
}

static void dect(output *o, const MTAMGMT_MTA_DECT *p)
{
    put(o,"{"); N(o,p,RegisterDectHandset); N(o,p,DeregisterDectHandset);
    S(o,p,HardwareVersion); S(o,p,RFPI); S(o,p,SoftwareVersion);
    /* PIN is deliberately excluded from general DECT output. */
    END(o);
}

static void battery(output *o, const MTAMGMT_MTA_BATTERY_INFO *p)
{
    put(o,"{"); S(o,p,ModelNumber); S(o,p,SerialNumber); S(o,p,PartNumber); S(o,p,ChargerFirmwareRevision); END(o);
}

static void callp(output *o, const MTAMGMT_MTA_CALLP *p)
{
    put(o,"{"); S(o,p,LCState); S(o,p,CallPState); S(o,p,LoopCurrent); END(o);
}

static void line(output *o, const MTAMGMT_MTA_LINETABLE_INFO *p)
{
    put(o,"{"); N(o,p,InstanceNumber); N(o,p,LineNumber); N(o,p,Status);
    S(o,p,HazardousPotential); S(o,p,ForeignEMF); S(o,p,ResistiveFaults); S(o,p,ReceiverOffHook);
    S(o,p,RingerEquivalency); S(o,p,CAName); N(o,p,CAPort); N(o,p,MWD); N(o,p,CallsNumber);
    N(o,p,CallsUpdateTime); N(o,p,OverCurrentFault); END(o);
}

static void flow(output *o, const MTAMGMT_MTA_SERVICE_FLOW *p)
{
    put(o,"{"); N(o,p,SFID); S(o,p,ServiceClassName); S(o,p,Direction); N(o,p,ScheduleType);
    N(o,p,DefaultFlow); N(o,p,NomGrantInterval); N(o,p,UnsolicitGrantSize); N(o,p,TolGrantJitter);
    N(o,p,NomPollInterval); N(o,p,MinReservedPkt); N(o,p,MaxTrafficRate); N(o,p,MinReservedRate);
    N(o,p,MaxTrafficBurst); S(o,p,TrafficType); N(o,p,NumberOfPackets); END(o);
}

static void handset(output *o, const MTAMGMT_MTA_HANDSETS_INFO *p)
{
    put(o,"{"); N(o,p,InstanceNumber); N(o,p,Status); S(o,p,LastActiveTime);
    S(o,p,HandsetName); S(o,p,HandsetFirmware); S(o,p,OperatingTN); S(o,p,SupportedTN); END(o);
}

static void dsx(output *o, const MTAMGMT_MTA_DSXLOG *p)
{
    put(o,"{"); S(o,p,Time); S(o,p,Description); N(o,p,ID); N(o,p,Level); END(o);
}

static void mtalog(output *o, const MTAMGMT_MTA_MTALOG_FULL *p)
{
    put(o,"{"); N(o,p,Index); N(o,p,EventID); S(o,p,EventLevel); S(o,p,Time);
    put(o,"\"pDescription\":");
    if (p->pDescription) quote(o,p->pDescription,4096); else put(o,"null");
    put(o,","); END(o);
}

static void calls(output *o, const MTAMGMT_MTA_CALLS *p)
{
    put(o,"{"); S(o,p,Codec); S(o,p,RemoteCodec); S(o,p,CallStartTime); S(o,p,CallEndTime);
    S(o,p,CWErrorRate); S(o,p,PktLossConcealment); N(o,p,JitterBufferAdaptive); N(o,p,Originator);
    IP(o,p,RemoteIPAddress); N(o,p,CallDuration);
    S(o,p,CWErrors); S(o,p,SNR); S(o,p,MicroReflections); S(o,p,DownstreamPower); S(o,p,UpstreamPower);
    S(o,p,EQIAverage); S(o,p,EQIMinimum); S(o,p,EQIMaximum); S(o,p,EQIInstantaneous);
    S(o,p,MOS_LQ); S(o,p,MOS_CQ); S(o,p,EchoReturnLoss); S(o,p,SignalLevel); S(o,p,NoiseLevel);
    S(o,p,LossRate); S(o,p,DiscardRate); S(o,p,BurstDensity); S(o,p,GapDensity); S(o,p,BurstDuration);
    S(o,p,GapDuration); S(o,p,RoundTripDelay); S(o,p,Gmin); S(o,p,RFactor); S(o,p,ExternalRFactor);
    S(o,p,JitterBufRate); S(o,p,JBNominalDelay); S(o,p,JBMaxDelay); S(o,p,JBAbsMaxDelay);
    S(o,p,TxPackets); S(o,p,TxOctets); S(o,p,RxPackets); S(o,p,RxOctets); S(o,p,PacketLoss); S(o,p,IntervalJitter);
    S(o,p,RemoteIntervalJitter); S(o,p,RemoteMOS_LQ); S(o,p,RemoteMOS_CQ); S(o,p,RemoteEchoReturnLoss);
    S(o,p,RemoteSignalLevel); S(o,p,RemoteNoiseLevel); S(o,p,RemoteLossRate); S(o,p,RemotePktLossConcealment);
    S(o,p,RemoteDiscardRate); S(o,p,RemoteBurstDensity); S(o,p,RemoteGapDensity); S(o,p,RemoteBurstDuration);
    S(o,p,RemoteGapDuration); S(o,p,RemoteRoundTripDelay); S(o,p,RemoteGmin); S(o,p,RemoteRFactor);
    S(o,p,RemoteExternalRFactor); N(o,p,RemoteJitterBufferAdaptive); S(o,p,RemoteJitterBufRate);
    S(o,p,RemoteJBNominalDelay); S(o,p,RemoteJBMaxDelay); S(o,p,RemoteJBAbsMaxDelay); END(o);
}

/* Only serialization is shared; allocation, typed HAL calls and NULL selection
 * are explicit in each adapter below. Vendor array ownership is unspecified:
 * worker exit reclaims memory; do not guess a vendor deallocator. */
static int array_result(output *o, int rc, ULONG count, const void *p, int omitted)
{
    if (rc || omitted) return rc;
    if (count > 4096 || (count && !p))
        return adapter_error(o->data, o->size, "Invalid HAL array/count");
    put(o, "count: %lu\ndata: [", count);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Server-local callbacks                                              */
/* ------------------------------------------------------------------ */

static pthread_mutex_t event_lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned event_count, event_a, event_b;
static MTAMGMT_MTA_STATUS last_event[8];
static int last_size, invalid_event;

static INT event(MTAMGMT_MTA_STATUS *p, int n, int which)
{
    int i;
    pthread_mutex_lock(&event_lock);
    event_count++;
    if (which == 1) event_a++; else event_b++;
    if (!p || n < 0 || n > 8) invalid_event = 1;
    else {
        last_size = n;
        for (i = 0; i < n; i++) {
            last_event[i] = p[i];
            if (p[i] < MTA_INIT || p[i] > MTA_REJECTED) invalid_event = 1;
        }
    }
    pthread_mutex_unlock(&event_lock);
    return 0;
}

static INT callback_a(MTAMGMT_MTA_STATUS *p, int n) { return event(p,n,1); }
static INT callback_b(MTAMGMT_MTA_STATUS *p, int n) { return event(p,n,2); }

/* ------------------------------------------------------------------ */
/* Lifecycle, DHCP, line table and service flow                         */
/* ------------------------------------------------------------------ */

/* COMMAND mta_hal_InitDB| */
static INT call_mta_hal_InitDB(const struct api_args *a, char *out, size_t cap)
{
    (void)a; (void)out; (void)cap;
    return mta_hal_InitDB();
}

/* COMMAND mta_hal_GetDHCPInfo|?output_null */
static INT call_mta_hal_GetDHCPInfo(const struct api_args *a, char *out, size_t cap)
{
    MTAMGMT_MTA_DHCP_INFO value = {0};
    output o = {out,cap,0,0};
    int null_out = flag(a,"output_null");
    INT rc = mta_hal_GetDHCPInfo(null_out ? NULL : &value);
    if (!rc && !null_out) { put(&o,"data: "); dhcp(&o,&value); put(&o,"\n"); }
    return complete(&o,rc);
}

/* COMMAND mta_hal_GetDHCPV6Info|?output_null */
static INT call_mta_hal_GetDHCPV6Info(const struct api_args *a, char *out, size_t cap)
{
    MTAMGMT_MTA_DHCPv6_INFO value = {0};
    output o = {out,cap,0,0};
    int null_out = flag(a,"output_null");
    INT rc = mta_hal_GetDHCPV6Info(null_out ? NULL : &value);
    if (!rc && !null_out) { put(&o,"data: "); dhcp6(&o,&value); put(&o,"\n"); }
    return complete(&o,rc);
}

/* COMMAND mta_hal_LineTableGetNumberOfEntries| */
static INT call_mta_hal_LineTableGetNumberOfEntries(const struct api_args *a, char *out, size_t cap)
{
    output o = {out,cap,0,0};
    (void)a;
    put(&o,"count: %lu\n",mta_hal_LineTableGetNumberOfEntries());
    return complete(&o,RETURN_OK);
}

/* COMMAND mta_hal_LineTableGetEntry|Index ?output_null */
static INT call_mta_hal_LineTableGetEntry(const struct api_args *a, char *out, size_t cap)
{
    ULONG index;
    MTAMGMT_MTA_LINETABLE_INFO value = {0};
    output o = {out,cap,0,0};
    int null_out = flag(a,"output_null");
    INT rc;
    if (index_value(a,"Index",&index)) return BAD_ARGS;
    rc = mta_hal_LineTableGetEntry(index,null_out ? NULL : &value);
    if (!rc && !null_out) { put(&o,"data: "); line(&o,&value); put(&o,"\n"); }
    return complete(&o,rc);
}

/* COMMAND mta_hal_TriggerDiagnostics|Index */
static INT call_mta_hal_TriggerDiagnostics(const struct api_args *a, char *out, size_t cap)
{
    ULONG index;
    (void)out; (void)cap;
    if (index_value(a,"Index",&index)) return BAD_ARGS;
    return mta_hal_TriggerDiagnostics(index);
}

/* COMMAND mta_hal_GetServiceFlow|?count_null ?array_null */
static INT call_mta_hal_GetServiceFlow(const struct api_args *a, char *out, size_t cap)
{
    ULONG count = 0, i;
    MTAMGMT_MTA_SERVICE_FLOW *values = NULL;
    output o = {out,cap,0,0};
    int count_null = flag(a,"count_null"), array_null = flag(a,"array_null");
    INT rc = mta_hal_GetServiceFlow(count_null ? NULL : &count,array_null ? NULL : &values);
    rc = array_result(&o,rc,count,values,count_null || array_null);
    if (!rc && !count_null && !array_null) {
        for (i=0; i<count; i++) { if (i) put(&o,","); flow(&o,&values[i]); }
        put(&o,"]\n");
    }
    return complete(&o,rc);
}

/* ------------------------------------------------------------------ */
/* DECT and call information                                           */
/* ------------------------------------------------------------------ */

/* COMMAND mta_hal_DectGetEnable|?output_null */
static INT call_mta_hal_DectGetEnable(const struct api_args *a, char *out, size_t cap)
{
    BOOLEAN value = 0;
    output o = {out,cap,0,0};
    int null_out = flag(a,"output_null");
    INT rc = mta_hal_DectGetEnable(null_out ? NULL : &value);
    if (!rc && !null_out) put(&o,"value: %lu\n",(ULONG)value);
    return complete(&o,rc);
}

/* COMMAND mta_hal_DectSetEnable|value */
static INT call_mta_hal_DectSetEnable(const struct api_args *a, char *out, size_t cap)
{
    BOOLEAN before = 0, after = 0;
    long long value;
    INT rc;
    output o = {out,cap,0,0};
    if (number(a,"value",-1,&value) || value < 0 || value > UCHAR_MAX) return BAD_ARGS;
    if (mta_hal_DectGetEnable(&before)) return adapter_error(out,cap,"Setter snapshot failed");
    rc = mta_hal_DectSetEnable((BOOLEAN)value);
    if (mta_hal_DectGetEnable(&after)) return adapter_error(out,cap,"Setter readback failed");
    put(&o,"readback_matches: %d\n",after == (rc ? before : (BOOLEAN)value));
    return complete(&o,rc);
}

/* COMMAND mta_hal_DectGetRegistrationMode|?output_null */
static INT call_mta_hal_DectGetRegistrationMode(const struct api_args *a, char *out, size_t cap)
{
    BOOLEAN value = 0;
    output o = {out,cap,0,0};
    int null_out = flag(a,"output_null");
    INT rc = mta_hal_DectGetRegistrationMode(null_out ? NULL : &value);
    if (!rc && !null_out) put(&o,"value: %lu\n",(ULONG)value);
    return complete(&o,rc);
}

/* COMMAND mta_hal_DectSetRegistrationMode|value */
static INT call_mta_hal_DectSetRegistrationMode(const struct api_args *a, char *out, size_t cap)
{
    BOOLEAN before = 0, after = 0;
    long long value;
    INT rc;
    output o = {out,cap,0,0};
    if (number(a,"value",-1,&value) || value < 0 || value > UCHAR_MAX) return BAD_ARGS;
    if (mta_hal_DectGetRegistrationMode(&before)) return adapter_error(out,cap,"Setter snapshot failed");
    rc = mta_hal_DectSetRegistrationMode((BOOLEAN)value);
    if (mta_hal_DectGetRegistrationMode(&after)) return adapter_error(out,cap,"Setter readback failed");
    put(&o,"readback_matches: %d\n",after == (rc ? before : (BOOLEAN)value));
    return complete(&o,rc);
}

/* COMMAND mta_hal_DectDeregisterDectHandset|uValue */
static INT call_mta_hal_DectDeregisterDectHandset(const struct api_args *a, char *out, size_t cap)
{
    ULONG index;
    (void)out; (void)cap;
    if (index_value(a,"uValue",&index)) return BAD_ARGS;
    return mta_hal_DectDeregisterDectHandset(index);
}

/* COMMAND mta_hal_GetDect|?output_null */
static INT call_mta_hal_GetDect(const struct api_args *a, char *out, size_t cap)
{
    MTAMGMT_MTA_DECT value = {0};
    output o = {out,cap,0,0};
    int null_out = flag(a,"output_null");
    INT rc = mta_hal_GetDect(null_out ? NULL : &value);
    if (!rc && !null_out) { put(&o,"data: "); dect(&o,&value); put(&o,"\n"); }
    return complete(&o,rc);
}

/* COMMAND mta_hal_GetDectPIN|?output_null */
static INT call_mta_hal_GetDectPIN(const struct api_args *a, char *out, size_t cap)
{
    char pin[128] = {0};
    output o = {out,cap,0,0};
    int null_out = flag(a,"output_null");
    INT rc = mta_hal_GetDectPIN(null_out ? NULL : pin);
    if (!rc && !null_out) {
        if (!memchr(pin,0,sizeof(pin))) return adapter_error(out,cap,"Unterminated PIN");
        put(&o,"pin: "); quote(&o,pin,sizeof(pin)); put(&o,"\n");
    }
    return complete(&o,rc);
}

/* COMMAND mta_hal_SetDectPIN|?pin ?output_null ?no_nul */
static INT call_mta_hal_SetDectPIN(const struct api_args *a, char *out, size_t cap)
{
    char pin[128] = {0}, before[128] = {0}, after[128] = {0};
    const argument *value = arg(a,"pin");
    int null_out = flag(a,"output_null");
    INT rc;
    output o = {out,cap,0,0};
    if (flag(a,"no_nul") == 1) memset(pin,'1',sizeof(pin));
    else if (!null_out) {
        if (!value || value->kind != 1 || strlen(value->value) >= sizeof(pin)) return BAD_ARGS;
        memcpy(pin,value->value,strlen(value->value));
    }
    if (mta_hal_GetDectPIN(before) || !memchr(before,0,sizeof(before)))
        return adapter_error(out,cap,"PIN snapshot failed");
    rc = mta_hal_SetDectPIN(null_out ? NULL : pin);
    if (mta_hal_GetDectPIN(after) || !memchr(after,0,sizeof(after)))
        return adapter_error(out,cap,"PIN readback failed");
    put(&o,"readback_matches: %d\n",rc ? !strcmp(before,after) :
        (!null_out && memchr(pin,0,sizeof(pin)) && !strcmp(pin,after)));
    return complete(&o,rc);
}

/* COMMAND mta_hal_GetHandsets|?count_null ?array_null */
static INT call_mta_hal_GetHandsets(const struct api_args *a, char *out, size_t cap)
{
    ULONG count = 0, i;
    MTAMGMT_MTA_HANDSETS_INFO *values = NULL;
    output o = {out,cap,0,0};
    int count_null = flag(a,"count_null"), array_null = flag(a,"array_null");
    INT rc = mta_hal_GetHandsets(count_null ? NULL : &count,array_null ? NULL : &values);
    rc = array_result(&o,rc,count,values,count_null || array_null);
    if (!rc && !count_null && !array_null) {
        for (i=0; i<count; i++) { if (i) put(&o,","); handset(&o,&values[i]); }
        put(&o,"]\n");
    }
    return complete(&o,rc);
}

/* COMMAND mta_hal_GetCalls|InstanceNumber ?count_null ?array_null */
static INT call_mta_hal_GetCalls(const struct api_args *a, char *out, size_t cap)
{
    ULONG index, count = 0, i;
    MTAMGMT_MTA_CALLS *values = NULL;
    output o = {out,cap,0,0};
    int count_null = flag(a,"count_null"), array_null = flag(a,"array_null");
    INT rc;
    if (index_value(a,"InstanceNumber",&index)) return BAD_ARGS;
    rc = mta_hal_GetCalls(index,count_null ? NULL : &count,array_null ? NULL : &values);
    rc = array_result(&o,rc,count,values,count_null || array_null);
    if (!rc && !count_null && !array_null) {
        for (i=0; i<count; i++) { if (i) put(&o,","); calls(&o,&values[i]); }
        put(&o,"]\n");
    }
    return complete(&o,rc);
}

/* COMMAND mta_hal_GetCALLP|LineNumber ?output_null */
static INT call_mta_hal_GetCALLP(const struct api_args *a, char *out, size_t cap)
{
    ULONG index;
    MTAMGMT_MTA_CALLP value = {0};
    output o = {out,cap,0,0};
    int null_out = flag(a,"output_null");
    INT rc;
    if (index_value(a,"LineNumber",&index)) return BAD_ARGS;
    rc = mta_hal_GetCALLP(index,null_out ? NULL : &value);
    if (!rc && !null_out) { put(&o,"data: "); callp(&o,&value); put(&o,"\n"); }
    return complete(&o,rc);
}

/* ------------------------------------------------------------------ */
/* Logging                                                             */
/* ------------------------------------------------------------------ */

/* COMMAND mta_hal_GetDSXLogs|?count_null ?array_null */
static INT call_mta_hal_GetDSXLogs(const struct api_args *a, char *out, size_t cap)
{
    ULONG count = 0, i;
    MTAMGMT_MTA_DSXLOG *values = NULL;
    output o = {out,cap,0,0};
    int count_null = flag(a,"count_null"), array_null = flag(a,"array_null");
    INT rc = mta_hal_GetDSXLogs(count_null ? NULL : &count,array_null ? NULL : &values);
    rc = array_result(&o,rc,count,values,count_null || array_null);
    if (!rc && !count_null && !array_null) {
        for (i=0; i<count; i++) { if (i) put(&o,","); dsx(&o,&values[i]); }
        put(&o,"]\n");
    }
    return complete(&o,rc);
}

/* COMMAND mta_hal_GetDSXLogEnable|?output_null */
static INT call_mta_hal_GetDSXLogEnable(const struct api_args *a, char *out, size_t cap)
{
    BOOLEAN value = 0;
    output o = {out,cap,0,0};
    int null_out = flag(a,"output_null");
    INT rc = mta_hal_GetDSXLogEnable(null_out ? NULL : &value);
    if (!rc && !null_out) put(&o,"value: %lu\n",(ULONG)value);
    return complete(&o,rc);
}

/* COMMAND mta_hal_SetDSXLogEnable|value */
static INT call_mta_hal_SetDSXLogEnable(const struct api_args *a, char *out, size_t cap)
{
    BOOLEAN before = 0, after = 0;
    long long value;
    INT rc;
    output o = {out,cap,0,0};
    if (number(a,"value",-1,&value) || value < 0 || value > UCHAR_MAX) return BAD_ARGS;
    if (mta_hal_GetDSXLogEnable(&before)) return adapter_error(out,cap,"Setter snapshot failed");
    rc = mta_hal_SetDSXLogEnable((BOOLEAN)value);
    if (mta_hal_GetDSXLogEnable(&after)) return adapter_error(out,cap,"Setter readback failed");
    put(&o,"readback_matches: %d\n",after == (rc ? before : (BOOLEAN)value));
    return complete(&o,rc);
}

/* COMMAND mta_hal_ClearDSXLog|value */
static INT call_mta_hal_ClearDSXLog(const struct api_args *a, char *out, size_t cap)
{
    long long value;
    (void)out; (void)cap;
    if (number(a,"value",-1,&value) || value < 0 || value > UCHAR_MAX) return BAD_ARGS;
    return mta_hal_ClearDSXLog((BOOLEAN)value);
}

/* COMMAND mta_hal_GetCallSignallingLogEnable|?output_null */
static INT call_mta_hal_GetCallSignallingLogEnable(const struct api_args *a, char *out, size_t cap)
{
    BOOLEAN value = 0;
    output o = {out,cap,0,0};
    int null_out = flag(a,"output_null");
    INT rc = mta_hal_GetCallSignallingLogEnable(null_out ? NULL : &value);
    if (!rc && !null_out) put(&o,"value: %lu\n",(ULONG)value);
    return complete(&o,rc);
}

/* COMMAND mta_hal_SetCallSignallingLogEnable|value */
static INT call_mta_hal_SetCallSignallingLogEnable(const struct api_args *a, char *out, size_t cap)
{
    BOOLEAN before = 0, after = 0;
    long long value;
    INT rc;
    output o = {out,cap,0,0};
    if (number(a,"value",-1,&value) || value < 0 || value > UCHAR_MAX) return BAD_ARGS;
    if (mta_hal_GetCallSignallingLogEnable(&before)) return adapter_error(out,cap,"Setter snapshot failed");
    rc = mta_hal_SetCallSignallingLogEnable((BOOLEAN)value);
    if (mta_hal_GetCallSignallingLogEnable(&after)) return adapter_error(out,cap,"Setter readback failed");
    put(&o,"readback_matches: %d\n",after == (rc ? before : (BOOLEAN)value));
    return complete(&o,rc);
}

/* COMMAND mta_hal_ClearCallSignallingLog|value */
static INT call_mta_hal_ClearCallSignallingLog(const struct api_args *a, char *out, size_t cap)
{
    long long value;
    (void)out; (void)cap;
    if (number(a,"value",-1,&value) || value < 0 || value > UCHAR_MAX) return BAD_ARGS;
    return mta_hal_ClearCallSignallingLog((BOOLEAN)value);
}

/* COMMAND mta_hal_GetMtaLog|?count_null ?array_null */
static INT call_mta_hal_GetMtaLog(const struct api_args *a, char *out, size_t cap)
{
    ULONG count = 0, i;
    MTAMGMT_MTA_MTALOG_FULL *values = NULL;
    output o = {out,cap,0,0};
    int count_null = flag(a,"count_null"), array_null = flag(a,"array_null");
    INT rc = mta_hal_GetMtaLog(count_null ? NULL : &count,array_null ? NULL : &values);
    rc = array_result(&o,rc,count,values,count_null || array_null);
    if (!rc && !count_null && !array_null) {
        for (i=0; i<count; i++) { if (i) put(&o,","); mtalog(&o,&values[i]); }
        put(&o,"]\n");
    }
    return complete(&o,rc);
}

/* ------------------------------------------------------------------ */
/* Battery                                                             */
/* ------------------------------------------------------------------ */

/* COMMAND mta_hal_BatteryGetInstalled|?output_null */
static INT call_mta_hal_BatteryGetInstalled(const struct api_args *a, char *out, size_t cap)
{
    BOOLEAN value = 0;
    output o = {out,cap,0,0};
    int null_out = flag(a,"output_null");
    INT rc = mta_hal_BatteryGetInstalled(null_out ? NULL : &value);
    if (!rc && !null_out) put(&o,"value: %lu\n",(ULONG)value);
    return complete(&o,rc);
}

/* COMMAND mta_hal_BatteryGetTotalCapacity|?output_null */
static INT call_mta_hal_BatteryGetTotalCapacity(const struct api_args *a, char *out, size_t cap)
{
    ULONG value = 0;
    output o = {out,cap,0,0};
    int null_out = flag(a,"output_null");
    INT rc = mta_hal_BatteryGetTotalCapacity(null_out ? NULL : &value);
    if (!rc && !null_out) put(&o,"value: %lu\n",value);
    return complete(&o,rc);
}

/* COMMAND mta_hal_BatteryGetActualCapacity|?output_null */
static INT call_mta_hal_BatteryGetActualCapacity(const struct api_args *a, char *out, size_t cap)
{
    ULONG value = 0;
    output o = {out,cap,0,0};
    int null_out = flag(a,"output_null");
    INT rc = mta_hal_BatteryGetActualCapacity(null_out ? NULL : &value);
    if (!rc && !null_out) put(&o,"value: %lu\n",value);
    return complete(&o,rc);
}

/* COMMAND mta_hal_BatteryGetRemainingCharge|?output_null */
static INT call_mta_hal_BatteryGetRemainingCharge(const struct api_args *a, char *out, size_t cap)
{
    ULONG value = 0;
    output o = {out,cap,0,0};
    int null_out = flag(a,"output_null");
    INT rc = mta_hal_BatteryGetRemainingCharge(null_out ? NULL : &value);
    if (!rc && !null_out) put(&o,"value: %lu\n",value);
    return complete(&o,rc);
}

/* COMMAND mta_hal_BatteryGetRemainingTime|?output_null */
static INT call_mta_hal_BatteryGetRemainingTime(const struct api_args *a, char *out, size_t cap)
{
    ULONG value = 0;
    output o = {out,cap,0,0};
    int null_out = flag(a,"output_null");
    INT rc = mta_hal_BatteryGetRemainingTime(null_out ? NULL : &value);
    if (!rc && !null_out) put(&o,"value: %lu\n",value);
    return complete(&o,rc);
}

/* COMMAND mta_hal_BatteryGetNumberofCycles|?output_null */
static INT call_mta_hal_BatteryGetNumberofCycles(const struct api_args *a, char *out, size_t cap)
{
    ULONG value = 0;
    output o = {out,cap,0,0};
    int null_out = flag(a,"output_null");
    INT rc = mta_hal_BatteryGetNumberofCycles(null_out ? NULL : &value);
    if (!rc && !null_out) put(&o,"value: %lu\n",value);
    return complete(&o,rc);
}

/* All string adapters retain a canary beyond the advertised capacity. */
static int battery_text_result(output *o, INT rc, const char *text, size_t capacity,
                               ULONG length, int out_null, int len_null)
{
    size_t i;
    for (i=capacity; i<4096; i++)
        if ((unsigned char)text[i] != 0xa5)
            return adapter_error(o->data,o->size,"HAL wrote beyond advertised buffer capacity");
    if (!len_null) put(o,"length: %lu\n",length);
    if (!rc && !out_null) {
        if (!memchr(text,0,capacity)) return adapter_error(o->data,o->size,"Unterminated output string");
        put(o,"text: "); quote(o,text,capacity); put(o,"\n");
    }
    return complete(o,rc);
}

/* COMMAND mta_hal_BatteryGetPowerStatus|?length ?output_null ?len_null */
static INT call_mta_hal_BatteryGetPowerStatus(const struct api_args *a, char *out, size_t cap)
{
    char text[4096];
    long long capacity;
    ULONG length;
    INT rc;
    output o = {out,cap,0,0};
    int out_null = flag(a,"output_null"), len_null = flag(a,"len_null");
    if (number(a,"length",128,&capacity) || capacity < 0 || capacity > 4096) return BAD_ARGS;
    memset(text,0xa5,sizeof(text)); length = (ULONG)capacity;
    rc = mta_hal_BatteryGetPowerStatus(out_null ? NULL : text,len_null ? NULL : &length);
    return battery_text_result(&o,rc,text,(size_t)capacity,length,out_null,len_null);
}

/* COMMAND mta_hal_BatteryGetCondition|?length ?output_null ?len_null */
static INT call_mta_hal_BatteryGetCondition(const struct api_args *a, char *out, size_t cap)
{
    char text[4096];
    long long capacity;
    ULONG length;
    INT rc;
    output o = {out,cap,0,0};
    int out_null = flag(a,"output_null"), len_null = flag(a,"len_null");
    if (number(a,"length",128,&capacity) || capacity < 0 || capacity > 4096) return BAD_ARGS;
    memset(text,0xa5,sizeof(text)); length = (ULONG)capacity;
    rc = mta_hal_BatteryGetCondition(out_null ? NULL : text,len_null ? NULL : &length);
    return battery_text_result(&o,rc,text,(size_t)capacity,length,out_null,len_null);
}

/* COMMAND mta_hal_BatteryGetStatus|?length ?output_null ?len_null */
static INT call_mta_hal_BatteryGetStatus(const struct api_args *a, char *out, size_t cap)
{
    char text[4096];
    long long capacity;
    ULONG length;
    INT rc;
    output o = {out,cap,0,0};
    int out_null = flag(a,"output_null"), len_null = flag(a,"len_null");
    if (number(a,"length",128,&capacity) || capacity < 0 || capacity > 4096) return BAD_ARGS;
    memset(text,0xa5,sizeof(text)); length = (ULONG)capacity;
    rc = mta_hal_BatteryGetStatus(out_null ? NULL : text,len_null ? NULL : &length);
    return battery_text_result(&o,rc,text,(size_t)capacity,length,out_null,len_null);
}

/* COMMAND mta_hal_BatteryGetLife|?length ?output_null ?len_null */
static INT call_mta_hal_BatteryGetLife(const struct api_args *a, char *out, size_t cap)
{
    char text[4096];
    long long capacity;
    ULONG length;
    INT rc;
    output o = {out,cap,0,0};
    int out_null = flag(a,"output_null"), len_null = flag(a,"len_null");
    if (number(a,"length",128,&capacity) || capacity < 0 || capacity > 4096) return BAD_ARGS;
    memset(text,0xa5,sizeof(text)); length = (ULONG)capacity;
    rc = mta_hal_BatteryGetLife(out_null ? NULL : text,len_null ? NULL : &length);
    return battery_text_result(&o,rc,text,(size_t)capacity,length,out_null,len_null);
}

/* COMMAND mta_hal_BatteryGetInfo|?output_null */
static INT call_mta_hal_BatteryGetInfo(const struct api_args *a, char *out, size_t cap)
{
    MTAMGMT_MTA_BATTERY_INFO value = {0};
    output o = {out,cap,0,0};
    int null_out = flag(a,"output_null");
    INT rc = mta_hal_BatteryGetInfo(null_out ? NULL : &value);
    if (!rc && !null_out) { put(&o,"data: "); battery(&o,&value); put(&o,"\n"); }
    return complete(&o,rc);
}

/* COMMAND mta_hal_BatteryGetPowerSavingModeStatus|?output_null */
static INT call_mta_hal_BatteryGetPowerSavingModeStatus(const struct api_args *a, char *out, size_t cap)
{
    ULONG value = 0;
    output o = {out,cap,0,0};
    int null_out = flag(a,"output_null");
    INT rc = mta_hal_BatteryGetPowerSavingModeStatus(null_out ? NULL : &value);
    if (!rc && !null_out) put(&o,"value: %lu\n",value);
    return complete(&o,rc);
}

/* ------------------------------------------------------------------ */
/* Reset counters, status, provisioning and callback registration       */
/* ------------------------------------------------------------------ */

/* COMMAND mta_hal_Get_MTAResetCount|?output_null */
static INT call_mta_hal_Get_MTAResetCount(const struct api_args *a, char *out, size_t cap)
{
    ULONG value = 0;
    output o = {out,cap,0,0};
    int null_out = flag(a,"output_null");
    INT rc = mta_hal_Get_MTAResetCount(null_out ? NULL : &value);
    if (!rc && !null_out) put(&o,"value: %lu\n",value);
    return complete(&o,rc);
}

/* COMMAND mta_hal_Get_LineResetCount|?output_null */
static INT call_mta_hal_Get_LineResetCount(const struct api_args *a, char *out, size_t cap)
{
    ULONG value = 0;
    output o = {out,cap,0,0};
    int null_out = flag(a,"output_null");
    INT rc = mta_hal_Get_LineResetCount(null_out ? NULL : &value);
    if (!rc && !null_out) put(&o,"value: %lu\n",value);
    return complete(&o,rc);
}

/* COMMAND mta_hal_ClearCalls|InstanceNumber */
static INT call_mta_hal_ClearCalls(const struct api_args *a, char *out, size_t cap)
{
    ULONG index;
    (void)out; (void)cap;
    if (index_value(a,"InstanceNumber",&index)) return BAD_ARGS;
    return mta_hal_ClearCalls(index);
}

/* COMMAND mta_hal_getDhcpStatus|?ipv4_null ?ipv6_null */
static INT call_mta_hal_getDhcpStatus(const struct api_args *a, char *out, size_t cap)
{
    MTAMGMT_MTA_STATUS ipv4 = 0, ipv6 = 0;
    output o = {out,cap,0,0};
    int ipv4_null = flag(a,"ipv4_null"), ipv6_null = flag(a,"ipv6_null");
    INT rc = mta_hal_getDhcpStatus(ipv4_null ? NULL : &ipv4,ipv6_null ? NULL : &ipv6);
    if (!rc) {
        if (!ipv4_null) put(&o,"ipv4: %d\n",ipv4);
        if (!ipv6_null) put(&o,"ipv6: %d\n",ipv6);
    }
    return complete(&o,rc);
}

/* COMMAND mta_hal_getConfigFileStatus|?output_null */
static INT call_mta_hal_getConfigFileStatus(const struct api_args *a, char *out, size_t cap)
{
    MTAMGMT_MTA_STATUS value = 0;
    output o = {out,cap,0,0};
    int null_out = flag(a,"output_null");
    INT rc = mta_hal_getConfigFileStatus(null_out ? NULL : &value);
    if (!rc && !null_out) put(&o,"value: %lu\n",(ULONG)value);
    return complete(&o,rc);
}

/* COMMAND mta_hal_getLineRegisterStatus|?array_size ?output_null */
static INT call_mta_hal_getLineRegisterStatus(const struct api_args *a, char *out, size_t cap)
{
    MTAMGMT_MTA_STATUS statuses[4096];
    long long size;
    int i, null_out = flag(a,"output_null");
    INT rc;
    output o = {out,cap,0,0};
    if (number(a,"array_size",8,&size) || size < INT_MIN || size > 4096) return BAD_ARGS;
    for (i=0; i<4096; i++) statuses[i] = (MTAMGMT_MTA_STATUS)-1;
    rc = mta_hal_getLineRegisterStatus(null_out ? NULL : statuses,(int)size);
    if (!rc && !null_out) {
        put(&o,"data: [");
        for (i=0; i<size; i++) put(&o,"%s%d",i ? "," : "",statuses[i]);
        put(&o,"]\n");
    }
    return complete(&o,rc);
}

/* COMMAND mta_hal_devResetNow|value */
static INT call_mta_hal_devResetNow(const struct api_args *a, char *out, size_t cap)
{
    long long value;
    (void)out; (void)cap;
    if (number(a,"value",-1,&value) || value < 0 || value > UCHAR_MAX) return BAD_ARGS;
    return mta_hal_devResetNow((BOOLEAN)value);
}

/* COMMAND mta_hal_getMtaOperationalStatus|?output_null */
static INT call_mta_hal_getMtaOperationalStatus(const struct api_args *a, char *out, size_t cap)
{
    MTAMGMT_MTA_STATUS value = 0;
    output o = {out,cap,0,0};
    int null_out = flag(a,"output_null");
    INT rc = mta_hal_getMtaOperationalStatus(null_out ? NULL : &value);
    if (!rc && !null_out) put(&o,"value: %lu\n",(ULONG)value);
    return complete(&o,rc);
}

/* COMMAND mta_hal_getMtaProvisioningStatus|?output_null */
static INT call_mta_hal_getMtaProvisioningStatus(const struct api_args *a, char *out, size_t cap)
{
    MTAMGMT_MTA_PROVISION_STATUS value = 0;
    output o = {out,cap,0,0};
    int null_out = flag(a,"output_null");
    INT rc = mta_hal_getMtaProvisioningStatus(null_out ? NULL : &value);
    if (!rc && !null_out) put(&o,"value: %lu\n",(ULONG)value);
    return complete(&o,rc);
}

static int hexbytes(const argument *a, char *dest, size_t capacity)
{
    size_t i, n;
    if (!a || a->kind != 1) return -1;
    n = strlen(a->value);
    if (n % 2 || n / 2 > capacity) return -1;
    for (i=0; i<n; i+=2) {
        char digits[3] = {a->value[i],a->value[i+1],0};
        if (!isxdigit((unsigned char)digits[0]) || !isxdigit((unsigned char)digits[1])) return -1;
        dest[i/2] = (char)strtoul(digits,NULL,16);
    }
    return 0;
}

/* COMMAND mta_hal_start_provisioning|?output_null ?MtaIPMode
 * ?DhcpOption2171CccV6DssID1Len ?DhcpOption2171CccV6DssID2Len
 * ?DhcpOption122Suboption1 ?DhcpOption122Suboption2
 * ?DhcpOption2171CccV6DssID1 ?DhcpOption2171CccV6DssID2 */
static INT call_mta_hal_start_provisioning(const struct api_args *a, char *out, size_t cap)
{
    MTAMGMT_PROVISIONING_PARAMS params = {0};
    const char *fields[] = {"MtaIPMode","DhcpOption2171CccV6DssID1Len","DhcpOption2171CccV6DssID2Len"};
    int *dest[] = {&params.MtaIPMode,&params.DhcpOption2171CccV6DssID1Len,&params.DhcpOption2171CccV6DssID2Len};
    long long value;
    size_t i;
    int null_out = flag(a,"output_null");
    (void)out; (void)cap;
    if (!null_out) {
        for (i=0; i<COUNT(fields); i++) {
            if (!arg(a,fields[i]) || number(a,fields[i],0,&value) || value < INT_MIN || value > INT_MAX)
                return BAD_ARGS;
            *dest[i] = (int)value;
        }
        if (hexbytes(arg(a,"DhcpOption122Suboption1"),params.DhcpOption122Suboption1,4) ||
            hexbytes(arg(a,"DhcpOption122Suboption2"),params.DhcpOption122Suboption2,4) ||
            hexbytes(arg(a,"DhcpOption2171CccV6DssID1"),params.DhcpOption2171CccV6DssID1,32) ||
            hexbytes(arg(a,"DhcpOption2171CccV6DssID2"),params.DhcpOption2171CccV6DssID2,32))
            return BAD_ARGS;
    }
    return mta_hal_start_provisioning(null_out ? NULL : &params);
}

/* COMMAND mta_hal_LineRegisterStatus_callback_register|mode ?observe_ms */
static INT call_mta_hal_LineRegisterStatus_callback_register(const struct api_args *a, char *out, size_t cap)
{
    const argument *mode = arg(a,"mode");
    struct timespec wait;
    long long duration;
    int i;
    output o = {out,cap,0,0};
    if (!mode || mode->kind != 1 || number(a,"observe_ms",1000,&duration) ||
        duration < 0 || duration > 5000) return BAD_ARGS;
    if (!strcmp(mode->value,"null")) mta_hal_LineRegisterStatus_callback_register(NULL);
    else if (!strcmp(mode->value,"replace")) {
        mta_hal_LineRegisterStatus_callback_register(callback_a);
        mta_hal_LineRegisterStatus_callback_register(callback_b);
    } else if (!strcmp(mode->value,"register")) mta_hal_LineRegisterStatus_callback_register(callback_a);
    else return BAD_ARGS;
    wait.tv_sec = (time_t)(duration/1000);
    wait.tv_nsec = (long)(duration%1000)*1000000L;
    while (nanosleep(&wait,&wait) < 0 && errno == EINTR) {}
    pthread_mutex_lock(&event_lock);
    put(&o,"events: %u\nevents_a: %u\nevents_b: %u\ninvalid_event: %d\ndata: [",
        event_count,event_a,event_b,invalid_event);
    for (i=0; i<last_size; i++) put(&o,"%s%d",i ? "," : "",last_event[i]);
    put(&o,"]\n");
    pthread_mutex_unlock(&event_lock);
    return complete(&o,RETURN_OK);
}

/* ------------------------------------------------------------------ */
/* API table: required keys, ?optional keys, adapter and native result   */
/* ------------------------------------------------------------------ */

struct api_entry {
    const char *name;
    const char *options;
    INT (*call)(const struct api_args *, char *, size_t);
    const char *return_kind;
    int write;
};

static const struct api_entry api_entries[] = {
    {"mta_hal_InitDB", "", call_mta_hal_InitDB, "status", 0},
    {"mta_hal_GetDHCPInfo", "?output_null", call_mta_hal_GetDHCPInfo, "status", 0},
    {"mta_hal_GetDHCPV6Info", "?output_null", call_mta_hal_GetDHCPV6Info, "status", 0},
    {"mta_hal_LineTableGetNumberOfEntries", "", call_mta_hal_LineTableGetNumberOfEntries, "count", 0},
    {"mta_hal_LineTableGetEntry", "Index ?output_null", call_mta_hal_LineTableGetEntry, "status", 0},
    {"mta_hal_TriggerDiagnostics", "Index", call_mta_hal_TriggerDiagnostics, "status", 1},
    {"mta_hal_GetServiceFlow", "?count_null ?array_null", call_mta_hal_GetServiceFlow, "status", 0},
    {"mta_hal_DectGetEnable", "?output_null", call_mta_hal_DectGetEnable, "status", 0},
    {"mta_hal_DectSetEnable", "value", call_mta_hal_DectSetEnable, "status", 1},
    {"mta_hal_DectGetRegistrationMode", "?output_null", call_mta_hal_DectGetRegistrationMode, "status", 0},
    {"mta_hal_DectSetRegistrationMode", "value", call_mta_hal_DectSetRegistrationMode, "status", 1},
    {"mta_hal_DectDeregisterDectHandset", "uValue", call_mta_hal_DectDeregisterDectHandset, "status", 1},
    {"mta_hal_GetDect", "?output_null", call_mta_hal_GetDect, "status", 0},
    {"mta_hal_GetDectPIN", "?output_null", call_mta_hal_GetDectPIN, "status", 0},
    {"mta_hal_SetDectPIN", "?pin ?output_null ?no_nul", call_mta_hal_SetDectPIN, "status", 1},
    {"mta_hal_GetHandsets", "?count_null ?array_null", call_mta_hal_GetHandsets, "status", 0},
    {"mta_hal_GetCalls", "InstanceNumber ?count_null ?array_null", call_mta_hal_GetCalls, "status", 0},
    {"mta_hal_GetCALLP", "LineNumber ?output_null", call_mta_hal_GetCALLP, "status", 0},
    {"mta_hal_GetDSXLogs", "?count_null ?array_null", call_mta_hal_GetDSXLogs, "status", 0},
    {"mta_hal_GetDSXLogEnable", "?output_null", call_mta_hal_GetDSXLogEnable, "status", 0},
    {"mta_hal_SetDSXLogEnable", "value", call_mta_hal_SetDSXLogEnable, "status", 1},
    {"mta_hal_ClearDSXLog", "value", call_mta_hal_ClearDSXLog, "status", 1},
    {"mta_hal_GetCallSignallingLogEnable", "?output_null", call_mta_hal_GetCallSignallingLogEnable, "status", 0},
    {"mta_hal_SetCallSignallingLogEnable", "value", call_mta_hal_SetCallSignallingLogEnable, "status", 1},
    {"mta_hal_ClearCallSignallingLog", "value", call_mta_hal_ClearCallSignallingLog, "status", 1},
    {"mta_hal_GetMtaLog", "?count_null ?array_null", call_mta_hal_GetMtaLog, "status", 0},
    {"mta_hal_BatteryGetInstalled", "?output_null", call_mta_hal_BatteryGetInstalled, "status", 0},
    {"mta_hal_BatteryGetTotalCapacity", "?output_null", call_mta_hal_BatteryGetTotalCapacity, "status", 0},
    {"mta_hal_BatteryGetActualCapacity", "?output_null", call_mta_hal_BatteryGetActualCapacity, "status", 0},
    {"mta_hal_BatteryGetRemainingCharge", "?output_null", call_mta_hal_BatteryGetRemainingCharge, "status", 0},
    {"mta_hal_BatteryGetRemainingTime", "?output_null", call_mta_hal_BatteryGetRemainingTime, "status", 0},
    {"mta_hal_BatteryGetNumberofCycles", "?output_null", call_mta_hal_BatteryGetNumberofCycles, "status", 0},
    {"mta_hal_BatteryGetPowerStatus", "?length ?output_null ?len_null", call_mta_hal_BatteryGetPowerStatus, "status", 0},
    {"mta_hal_BatteryGetCondition", "?length ?output_null ?len_null", call_mta_hal_BatteryGetCondition, "status", 0},
    {"mta_hal_BatteryGetStatus", "?length ?output_null ?len_null", call_mta_hal_BatteryGetStatus, "status", 0},
    {"mta_hal_BatteryGetLife", "?length ?output_null ?len_null", call_mta_hal_BatteryGetLife, "status", 0},
    {"mta_hal_BatteryGetInfo", "?output_null", call_mta_hal_BatteryGetInfo, "status", 0},
    {"mta_hal_BatteryGetPowerSavingModeStatus", "?output_null", call_mta_hal_BatteryGetPowerSavingModeStatus, "status", 0},
    {"mta_hal_Get_MTAResetCount", "?output_null", call_mta_hal_Get_MTAResetCount, "status", 0},
    {"mta_hal_Get_LineResetCount", "?output_null", call_mta_hal_Get_LineResetCount, "status", 0},
    {"mta_hal_ClearCalls", "InstanceNumber", call_mta_hal_ClearCalls, "status", 1},
    {"mta_hal_getDhcpStatus", "?ipv4_null ?ipv6_null", call_mta_hal_getDhcpStatus, "status", 0},
    {"mta_hal_getConfigFileStatus", "?output_null", call_mta_hal_getConfigFileStatus, "status", 0},
    {"mta_hal_getLineRegisterStatus", "?array_size ?output_null", call_mta_hal_getLineRegisterStatus, "status", 0},
    {"mta_hal_devResetNow", "value", call_mta_hal_devResetNow, "status", 1},
    {"mta_hal_getMtaOperationalStatus", "?output_null", call_mta_hal_getMtaOperationalStatus, "status", 0},
    {"mta_hal_getMtaProvisioningStatus", "?output_null", call_mta_hal_getMtaProvisioningStatus, "status", 0},
    {"mta_hal_start_provisioning", "?output_null ?MtaIPMode ?DhcpOption2171CccV6DssID1Len ?DhcpOption2171CccV6DssID2Len ?DhcpOption122Suboption1 ?DhcpOption122Suboption2 ?DhcpOption2171CccV6DssID1 ?DhcpOption2171CccV6DssID2", call_mta_hal_start_provisioning, "status", 1},
    {"mta_hal_LineRegisterStatus_callback_register", "mode ?observe_ms", call_mta_hal_LineRegisterStatus_callback_register, "void", 1},
};

static const struct api_entry *find_api(const char *name)
{
    size_t i;
    for (i=0; i<COUNT(api_entries); i++)
        if (!strcmp(name,api_entries[i].name)) return &api_entries[i];
    return NULL;
}

/* Validate fields independently of argv/JSON order. Common safety keys are
 * accepted by every adapter but never replace API-specific required keys. */
static int valid_options(const struct api_entry *entry, const struct api_args *a)
{
    const char *cursor = entry->options;
    size_t matched = 0, i;
    for (i=0; i<a->count; i++)
        if (!strcmp(a->args[i].key,"allow_write") || !strcmp(a->args[i].key,"unsafe")) matched++;
    while (*cursor) {
        const char *key;
        size_t length;
        int optional = *cursor == '?', found = 0;
        if (optional) cursor++;
        key = cursor;
        while (*cursor && *cursor != ' ') cursor++;
        length = (size_t)(cursor-key);
        for (i=0; i<a->count; i++) {
            if (strlen(a->args[i].key) == length && !strncmp(a->args[i].key,key,length)) {
                found = 1; matched++; break;
            }
        }
        if (!optional && !found) return 0;
        while (*cursor == ' ') cursor++;
    }
    return matched == a->count;
}

static int format_api_result(INT rc, const struct api_entry *entry, const char *detail, output *o)
{
    if (rc == BAD_ARGS) return error(o,"input","Missing or invalid native argument");
    if (rc == CONTRACT_ERROR) {
        put(o,"status: -1\n%s",detail);
        return VL_HAL_ERROR;
    }
    put(o,"status: %d\nreturn_kind: %s\n",rc,entry->return_kind);
    if (rc) put(o,"error_kind: hal\nerror: HAL operation failed\n");
    /* Readback and buffer length remain observable on native rejection. */
    put(o,"%s",detail);
    return rc == RETURN_OK ? VL_OK : VL_HAL_ERROR;
}

static int invoke(const char *api, const inputs *in, output *o)
{
    const struct api_entry *entry = find_api(api);
    const argument *mode;
    size_t i;
    long long value;
    int rc, unsafe = 0;
    char *detail;
    if (!entry) return error(o,"input","Unknown MTA API");
    if (!valid_options(entry,in))
        return error(o,"input","Missing required or unknown API options; use --list-apis");
    if (flag(in,"allow_write") < 0 || flag(in,"unsafe") < 0)
        return error(o,"input","Approval flags must be 0 or 1");
    for (i=0; i<in->count; i++) {
        const char *key = in->args[i].key;
        if (strstr(key,"_null") || !strcmp(key,"no_nul")) {
            int f = flag(in,key);
            if (f < 0) return error(o,"input","Pointer flags must be 0 or 1");
            unsafe |= f;
        }
    }
    if (number(in,"length",128,&value)) return error(o,"input","Invalid length");
    unsafe |= value < 128;
    if (number(in,"array_size",8,&value)) return error(o,"input","Invalid array size");
    unsafe |= value <= 0 || value > 8;
    mode = arg(in,"mode");
    if (mode && mode->kind == 1 && !strcmp(mode->value,"null")) unsafe = 1;
    if (unsafe && (!enabled("MTA_VL_ALLOW_UNSAFE") || flag(in,"unsafe") != 1))
        return error(o,"safety","Unsafe native probes require server and request approval");
    if (entry->write && (!enabled("MTA_VL_ALLOW_WRITES") || flag(in,"allow_write") != 1))
        return error(o,"safety","State-changing calls require server and request approval");
    if (entry->call != call_mta_hal_InitDB && mta_hal_InitDB())
        return error(o,"initialization","mta_hal_InitDB failed; requested API was not called");
    detail = calloc(1,o->size);
    if (!detail) return error(o,"worker","Cannot allocate adapter result");
    rc = entry->call(in,detail,o->size);
    rc = format_api_result(rc,entry,detail,o);
    free(detail);
    return rc;
}

/* Each request owns a disposable process. The parent never initializes the
 * vendor HAL; worker crashes/timeouts are not native RETURN_ERR results. */
static int isolated(const char *api, const inputs *in, output *o)
{
    int fds[2], status=0, rc=VL_HAL_ERROR;
    pid_t pid;
    size_t used=0;
    if (pipe(fds)<0) return error(o,"worker","pipe failed");
    pid=fork();
    if (pid<0) { close(fds[0]); close(fds[1]); return error(o,"worker","fork failed"); }
    if (pid==0) {
        size_t sent=0;
        int code;
        close(fds[0]);
        code=invoke(api,in,o);
        if (o->bad) code=error(o,"contract","HAL output exceeds response limit");
        while (sent<o->used) {
            ssize_t n=write(fds[1],o->data+sent,o->used-sent);
            if (n<0 && errno==EINTR) continue;
            if (n<=0) _exit(3);
            sent+=(size_t)n;
        }
        close(fds[1]);
        _exit(code);
    }
    close(fds[1]);
    for (;;) {
        struct pollfd pfd={fds[0],POLLIN,0};
        int ready=poll(&pfd,1,10000);
        ssize_t n;
        if (ready<0 && errno==EINTR) continue;
        if (ready<=0) { kill(pid,SIGKILL); break; }
        n=read(fds[0],o->data+used,o->size-1-used);
        if (n<=0) break;
        used+=(size_t)n;
        if (used==o->size-1) { kill(pid,SIGKILL); break; }
    }
    close(fds[0]);
    while (waitpid(pid,&status,0)<0 && errno==EINTR) {}
    o->data[used]=0;
    o->used=used;
    if (WIFSIGNALED(status))
        return error(o,"worker","HAL worker crashed or exceeded deadline; no HAL return observed");
    if (WIFEXITED(status) && WEXITSTATUS(status)<=VL_HAL_ERROR && used) rc=WEXITSTATUS(status);
    else return error(o,"worker","HAL worker produced no complete result");
    return rc;
}

/* ------------------------------------------------------------------ */
/* Command dispatch                                                    */
/* ------------------------------------------------------------------ */

/* Flat tokens are typed by their API field: PIN and provisioning hex stay
 * strings even when entirely numeric. Use JSON for whitespace/empty strings. */
static int string_field(const char *key)
{
    return !strcmp(key,"pin") || !strcmp(key,"mode") ||
        !strcmp(key,"DhcpOption122Suboption1") || !strcmp(key,"DhcpOption122Suboption2") ||
        !strcmp(key,"DhcpOption2171CccV6DssID1") || !strcmp(key,"DhcpOption2171CccV6DssID2");
}

int mta_dispatch_command(char *request, char *response, size_t size)
{
    inputs in = {0};
    output o = {response,size,0,0};
    char *save = NULL, *token, *name = NULL;
    int listing = 0;
    size_t i;
    if (!response || size<2) return VL_INVALID_REQUEST;
    response[0]=0;
    if (!request || strnlen(request,VL_MAX_PAYLOAD)>=VL_MAX_PAYLOAD)
        return error(&o,"input","Missing or oversized request");
    token = strtok_r(request," \t\r\n",&save);
    while (token) {
        char *key, *value, *equals;
        argument *a;
        if (!strcmp(token,"--list-apis")) {
            if (name || listing) return error(&o,"input","Multiple commands");
            listing = 1;
        } else {
            if (strncmp(token,"--",2) || !token[2])
                return error(&o,"input","Expected --key=value or --key value");
            key = token+2;
            equals = strchr(key,'=');
            if (equals) { *equals=0; value=equals+1; }
            else value = strtok_r(NULL," \t\r\n",&save);
            if (!value || !*value || !strncmp(value,"--",2))
                return error(&o,"input","Missing option value");
            if (!strcmp(key,"mta-api")) {
                if (name || listing) return error(&o,"input","Multiple commands");
                name = value;
            } else {
                if (in.count == ARG_COUNT || arg(&in,key) ||
                    strlen(key)>=sizeof(in.args[0].key) || strlen(value)>=sizeof(in.args[0].value))
                    return error(&o,"input","Duplicate, oversized or excessive options");
                a = &in.args[in.count++];
                strcpy(a->key,key);
                strcpy(a->value,value);
                a->kind = string_field(key) || !strcmp(value,"ULONG_MAX") ? 1 : 0;
                if (!a->kind) {
                    const char *digit = value;
                    if (*digit=='-') digit++;
                    if (!*digit || strspn(digit,"0123456789") != strlen(digit))
                        return error(&o,"input","Expected integer option value");
                }
            }
        }
        token = strtok_r(NULL," \t\r\n",&save);
    }
    if (listing) {
        if (in.count) return error(&o,"input","List takes no arguments");
        put(&o,"status: 0\n");
        for (i=0; i<COUNT(api_entries); i++)
            put(&o,"api: %s options: %s ?allow_write ?unsafe\n",api_entries[i].name,api_entries[i].options);
        return o.bad ? error(&o,"contract","API list exceeds response limit") : VL_OK;
    }
    if (!name) return error(&o,"input","Missing --mta-api selector");
    return isolated(name,&in,&o);
}

/* ------------------------------------------------------------------ */
/* JSON dispatch: flat integers, strings and null, parsed before HAL    */
/* ------------------------------------------------------------------ */

static void space(const char **p) { while (isspace((unsigned char)**p)) ++*p; }

static int string(const char **p, char *dest, size_t size)
{
    size_t n = 0;
    if (*(*p)++ != '"') return -1;
    while (**p && **p != '"') {
        unsigned char c = (unsigned char)*(*p)++;
        if (c < 32) return -1;
        if (c == '\\') {
            c = (unsigned char)*(*p)++;
            if (c != '"' && c != '\\' && c != '/') return -1;
        }
        if (n+1 >= size) return -1;
        dest[n++] = (char)c;
    }
    if (**p != '"') return -1;
    ++*p;
    dest[n]=0;
    return 0;
}

static int parse_json(const char *p, inputs *in)
{
    memset(in,0,sizeof(*in));
    space(&p);
    if (*p++ != '{') return -1;
    space(&p);
    if (*p != '}') for (;;) {
        argument *a;
        size_t n;
        const char *start;
        if (in->count == ARG_COUNT) return -1;
        a = &in->args[in->count];
        if (*p != '"' || string(&p,a->key,sizeof(a->key)) || arg(in,a->key)) return -1;
        space(&p);
        if (*p++ != ':') return -1;
        space(&p);
        if (*p == '"') {
            a->kind = 1;
            if (string(&p,a->value,sizeof(a->value))) return -1;
        } else if (!strncmp(p,"null",4)) {
            a->kind = 2;
            p+=4;
        } else {
            start = p;
            a->kind = 0;
            if (*p == '-') p++;
            if (!isdigit((unsigned char)*p)) return -1;
            if (*p == '0' && isdigit((unsigned char)p[1])) return -1;
            while (isdigit((unsigned char)*p)) p++;
            n = (size_t)(p-start);
            if (n>=sizeof(a->value)) return -1;
            memcpy(a->value,start,n);
            a->value[n]=0;
        }
        in->count++;
        space(&p);
        if (*p != ',') break;
        p++; space(&p);
    }
    if (*p++ != '}') return -1;
    space(&p);
    return *p ? -1 : 0;
}

int mta_dispatch_json(char *request, char *response, size_t size)
{
    inputs in;
    output o = {response,size,0,0};
    char *separator;
    if (!response || size<2) return VL_INVALID_REQUEST;
    response[0]=0;
    if (!request || strnlen(request,VL_MAX_PAYLOAD)>=VL_MAX_PAYLOAD)
        return error(&o,"input","Missing or oversized request");
    separator = strchr(request,'\n');
    if (!separator) return error(&o,"input","Expected API newline JSON");
    *separator++=0;
    if (parse_json(separator,&in))
        return error(&o,"input","Expected flat JSON object with unique keys; integers, strings, null only");
    return isolated(request,&in,&o);
}
