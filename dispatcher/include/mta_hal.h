/*
 * Copyright 2023 RDK Management. Licensed under the Apache License, Version 2.0.
 * http://www.apache.org/licenses/LICENSE-2.0
 * Compact declaration-only transcription of the user-supplied mta_hal.h.
 * Preserve native unsigned long width and structure order; do not pack.
 */
#ifndef MTA_HAL_H
#define MTA_HAL_H
#include <stdint.h>
#include <netinet/in.h>
#define ULONG unsigned long
#define CHAR char
#define UCHAR unsigned char
#define BOOLEAN UCHAR
#define INT int
#define RETURN_OK 0
#define RETURN_ERR (-1)
#define MTA_HAL_SHORT_VALUE_LEN 16
#define MTA_HAL_LONG_VALUE_LEN 64
#define MTA_LINENUMBER 8
#define DECT_MAX_HANDSETS 5
#define MTA_DHCPOPTION122SUBOPTION1_MAX 4
#define MTA_DHCPOPTION122SUBOPTION2_MAX 4
#define MTA_DHCPOPTION122CCCV6DSSID1_MAX 32
#define MTA_DHCPOPTION122CCCV6DSSID2_MAX 32
typedef union { unsigned char Dot[4]; uint32_t Value; } MTA_IPV4_ADDRESS;
typedef struct {
    ULONG RegisterDectHandset, DeregisterDectHandset;
    char HardwareVersion[64], RFPI[64], SoftwareVersion[64], PIN[64];
} MTAMGMT_MTA_DECT, *PMTAMGMT_MTA_DECT;
typedef struct {
    ULONG InstanceNumber;
    BOOLEAN Status;
    char LastActiveTime[64], HandsetName[64], HandsetFirmware[64], OperatingTN[64], SupportedTN[64];
} MTAMGMT_MTA_HANDSETS_INFO, *PMTAMGMT_MTA_HANDSETS_INFO;
typedef struct {
    MTA_IPV4_ADDRESS IPAddress;
    CHAR BootFileName[256], FQDN[64];
    MTA_IPV4_ADDRESS SubnetMask, Gateway;
    ULONG LeaseTimeRemaining;
    CHAR RebindTimeRemaining[64], RenewTimeRemaining[64];
    MTA_IPV4_ADDRESS PrimaryDNS, SecondaryDNS;
    CHAR DHCPOption3[64], DHCPOption6[64], DHCPOption7[64], DHCPOption8[64], PCVersion[64], MACAddress[64];
    MTA_IPV4_ADDRESS PrimaryDHCPServer, SecondaryDHCPServer;
} MTAMGMT_MTA_DHCP_INFO, *PMTAMGMT_MTA_DHCP_INFO;
typedef struct {
    CHAR IPV6Address[INET6_ADDRSTRLEN], BootFileName[256], FQDN[64];
    CHAR Prefix[INET6_ADDRSTRLEN], Gateway[INET6_ADDRSTRLEN];
    ULONG LeaseTimeRemaining;
    CHAR RebindTimeRemaining[64], RenewTimeRemaining[64];
    CHAR PrimaryDNS[INET6_ADDRSTRLEN], SecondaryDNS[INET6_ADDRSTRLEN];
    CHAR DHCPOption3[64], DHCPOption6[64], DHCPOption7[64], DHCPOption8[64], PCVersion[64], MACAddress[64];
    CHAR PrimaryDHCPv6Server[INET6_ADDRSTRLEN], SecondaryDHCPv6Server[INET6_ADDRSTRLEN];
} MTAMGMT_MTA_DHCPv6_INFO, *PMTAMGMT_MTA_DHCPv6_INFO;
typedef struct {
    ULONG SFID;
    CHAR ServiceClassName[256], Direction[16];
    ULONG ScheduleType;
    BOOLEAN DefaultFlow;
    ULONG NomGrantInterval, UnsolicitGrantSize, TolGrantJitter, NomPollInterval, MinReservedPkt;
    ULONG MaxTrafficRate, MinReservedRate, MaxTrafficBurst;
    CHAR TrafficType[64];
    ULONG NumberOfPackets;
} MTAMGMT_MTA_SERVICE_FLOW, *PMTAMGMT_MTA_SERVICE_FLOW;
typedef struct {
    CHAR Codec[64], RemoteCodec[64], CallStartTime[64], CallEndTime[64];
    CHAR CWErrorRate[16], PktLossConcealment[16];
    BOOLEAN JitterBufferAdaptive, Originator;
    MTA_IPV4_ADDRESS RemoteIPAddress;
    ULONG CallDuration;
    CHAR CWErrors[16], SNR[16], MicroReflections[16], DownstreamPower[16], UpstreamPower[16];
    CHAR EQIAverage[16], EQIMinimum[16], EQIMaximum[16], EQIInstantaneous[16], MOS_LQ[16], MOS_CQ[16];
    CHAR EchoReturnLoss[16], SignalLevel[16], NoiseLevel[16], LossRate[16], DiscardRate[16];
    CHAR BurstDensity[16], GapDensity[16], BurstDuration[16], GapDuration[16], RoundTripDelay[16], Gmin[16];
    CHAR RFactor[16], ExternalRFactor[16], JitterBufRate[16], JBNominalDelay[16], JBMaxDelay[16], JBAbsMaxDelay[16];
    CHAR TxPackets[16], TxOctets[16], RxPackets[16], RxOctets[16], PacketLoss[16], IntervalJitter[16];
    CHAR RemoteIntervalJitter[16], RemoteMOS_LQ[16], RemoteMOS_CQ[16], RemoteEchoReturnLoss[16];
    CHAR RemoteSignalLevel[16], RemoteNoiseLevel[16], RemoteLossRate[16], RemotePktLossConcealment[16];
    CHAR RemoteDiscardRate[16], RemoteBurstDensity[16], RemoteGapDensity[16], RemoteBurstDuration[16], RemoteGapDuration[16];
    CHAR RemoteRoundTripDelay[16], RemoteGmin[16], RemoteRFactor[16], RemoteExternalRFactor[16];
    BOOLEAN RemoteJitterBufferAdaptive;
    CHAR RemoteJitterBufRate[16], RemoteJBNominalDelay[16], RemoteJBMaxDelay[16], RemoteJBAbsMaxDelay[16];
} MTAMGMT_MTA_CALLS, *PMTAMGMT_MTA_CALLS;
typedef struct {
    ULONG InstanceNumber, LineNumber, Status;
    CHAR HazardousPotential[128], ForeignEMF[128], ResistiveFaults[128], ReceiverOffHook[128];
    CHAR RingerEquivalency[64], CAName[64];
    ULONG CAPort, MWD, CallsNumber;
    PMTAMGMT_MTA_CALLS pCalls;
    ULONG CallsUpdateTime, OverCurrentFault;
} MTAMGMT_MTA_LINETABLE_INFO, *PMTAMGMT_MTA_LINETABLE_INFO;
typedef struct { CHAR LCState[64], CallPState[64], LoopCurrent[64]; } MTAMGMT_MTA_CALLP, *PMTAMGMT_MTA_CALLP;
typedef struct { CHAR Time[64], Description[128]; ULONG ID, Level; } MTAMGMT_MTA_DSXLOG, *PMTAMGMT_MTA_DSXLOG;
typedef struct { ULONG Index, EventID; CHAR EventLevel[64], Time[64]; CHAR *pDescription; } MTAMGMT_MTA_MTALOG_FULL, *PMTAMGMT_MTA_MTALOG_FULL;
typedef struct { CHAR ModelNumber[32], SerialNumber[32], PartNumber[32], ChargerFirmwareRevision[32]; } MTAMGMT_MTA_BATTERY_INFO, *PMTAMGMT_MTA_BATTERY_INFO;
typedef enum { MTA_INIT, MTA_START, MTA_COMPLETE, MTA_ERROR, MTA_REJECTED } MTAMGMT_MTA_STATUS;
typedef enum { MTA_PROVISIONED, MTA_NON_PROVISIONED } MTAMGMT_MTA_PROVISION_STATUS;
typedef enum { MTA_IPV4, MTA_IPV6, MTA_DUAL_STACK } MTAMGMT_MTA_PROV_IP_MODE;
typedef struct {
    INT MtaIPMode, DhcpOption2171CccV6DssID1Len, DhcpOption2171CccV6DssID2Len;
    CHAR DhcpOption122Suboption1[5], DhcpOption122Suboption2[5];
    CHAR DhcpOption2171CccV6DssID1[33], DhcpOption2171CccV6DssID2[33];
} MTAMGMT_PROVISIONING_PARAMS, *PMTAMGMT_MTA_PROVISIONING_PARAMS;
INT mta_hal_InitDB(void);
INT mta_hal_GetDHCPInfo(PMTAMGMT_MTA_DHCP_INFO);
INT mta_hal_GetDHCPV6Info(PMTAMGMT_MTA_DHCPv6_INFO);
ULONG mta_hal_LineTableGetNumberOfEntries(void);
INT mta_hal_LineTableGetEntry(ULONG, PMTAMGMT_MTA_LINETABLE_INFO);
INT mta_hal_TriggerDiagnostics(ULONG);
INT mta_hal_GetServiceFlow(ULONG *, PMTAMGMT_MTA_SERVICE_FLOW *);
INT mta_hal_DectGetEnable(BOOLEAN *);
INT mta_hal_DectSetEnable(BOOLEAN);
INT mta_hal_DectGetRegistrationMode(BOOLEAN *);
INT mta_hal_DectSetRegistrationMode(BOOLEAN);
INT mta_hal_DectDeregisterDectHandset(ULONG);
INT mta_hal_GetDect(PMTAMGMT_MTA_DECT);
INT mta_hal_GetDectPIN(char *);
INT mta_hal_SetDectPIN(char *);
INT mta_hal_GetHandsets(ULONG *, PMTAMGMT_MTA_HANDSETS_INFO *);
INT mta_hal_GetCalls(ULONG, ULONG *, PMTAMGMT_MTA_CALLS *);
INT mta_hal_GetCALLP(ULONG, PMTAMGMT_MTA_CALLP);
INT mta_hal_GetDSXLogs(ULONG *, PMTAMGMT_MTA_DSXLOG *);
INT mta_hal_GetDSXLogEnable(BOOLEAN *);
INT mta_hal_SetDSXLogEnable(BOOLEAN);
INT mta_hal_ClearDSXLog(BOOLEAN);
INT mta_hal_GetCallSignallingLogEnable(BOOLEAN *);
INT mta_hal_SetCallSignallingLogEnable(BOOLEAN);
INT mta_hal_ClearCallSignallingLog(BOOLEAN);
INT mta_hal_GetMtaLog(ULONG *, PMTAMGMT_MTA_MTALOG_FULL *);
INT mta_hal_BatteryGetInstalled(BOOLEAN *);
INT mta_hal_BatteryGetTotalCapacity(ULONG *);
INT mta_hal_BatteryGetActualCapacity(ULONG *);
INT mta_hal_BatteryGetRemainingCharge(ULONG *);
INT mta_hal_BatteryGetRemainingTime(ULONG *);
INT mta_hal_BatteryGetNumberofCycles(ULONG *);
INT mta_hal_BatteryGetPowerStatus(CHAR *, ULONG *);
INT mta_hal_BatteryGetCondition(CHAR *, ULONG *);
INT mta_hal_BatteryGetStatus(CHAR *, ULONG *);
INT mta_hal_BatteryGetLife(CHAR *, ULONG *);
INT mta_hal_BatteryGetInfo(PMTAMGMT_MTA_BATTERY_INFO);
INT mta_hal_BatteryGetPowerSavingModeStatus(ULONG *);
INT mta_hal_Get_MTAResetCount(ULONG *);
INT mta_hal_Get_LineResetCount(ULONG *);
INT mta_hal_ClearCalls(ULONG);
INT mta_hal_getDhcpStatus(MTAMGMT_MTA_STATUS *, MTAMGMT_MTA_STATUS *);
INT mta_hal_getConfigFileStatus(MTAMGMT_MTA_STATUS *);
INT mta_hal_getLineRegisterStatus(MTAMGMT_MTA_STATUS *, int);
INT mta_hal_devResetNow(BOOLEAN);
INT mta_hal_getMtaOperationalStatus(MTAMGMT_MTA_STATUS *);
INT mta_hal_getMtaProvisioningStatus(MTAMGMT_MTA_PROVISION_STATUS *);
INT mta_hal_start_provisioning(PMTAMGMT_MTA_PROVISIONING_PARAMS);
typedef INT (*mta_hal_getLineRegisterStatus_callback)(MTAMGMT_MTA_STATUS *, int);
void mta_hal_LineRegisterStatus_callback_register(mta_hal_getLineRegisterStatus_callback);
#endif
