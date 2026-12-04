#pragma once
#include "DGKBase.h"

// Multiplayer (DBPro's DirectPlay commands, here over TCP/IP: see DGKMultiplayer.cpp)

void dbPerformChecklistForNetConnections(void);
void dbSetNetConnections(int index);
void dbSetNetConnections(int index, const char* ipaddress);
void dbSetNetConnection(int index);
void dbSetNetConnection(int index, const char* ipaddress);
void dbPerformChecklistForNetSessions(void);
void dbPerformChecklistForNetPlayers(void);

void dbCreateNetGame(const char* gamename, const char* name, int playermax);
void dbCreateNetGame(const char* gamename, const char* name, int playermax, int flagnum);
void dbJoinNetGame(int sessionnum, const char* name);
void dbFreeNetGame(void);
int dbDefaultNetGame(const char* lpGameName, const char* lpPlayerName, int PlayerMax, int FlagNum);

void dbCreateNetPlayer(const char* playername);
int dbCreateNetPlayerEx(const char* playername);
void dbDestroyNetPlayer(int playerid);
void dbFreeNetPlayer(int playerid);

void dbSendNetMessageInteger(int playerid, int MessageData);
void dbSendNetMessageFloat(int playerid, float MessageData);
void dbSendNetMessageString(int playerid, const char* pMessageData);
void dbSendNetMessageMemblock(int playerid, int mbi);
void dbSendNetMessageMemblock(int playerid, int mbi, int gua);
void dbSendNetMessageImage(int playerid, int imageindex, int gua);
void dbSendNetMessageBitmap(int playerid, int bitmapindex, int gua);
void dbSendNetMessageSound(int playerid, int soundindex, int gua);
void dbSendNetMessageMesh(int playerid, int meshindex, int gua);

void dbGetNetMessage(void);
int dbNetMessageExists(void);
int dbNetMessageType(void);
int dbNetMessagePlayerFrom(void);
int dbNetMessagePlayerTo(void);
int dbNetMessageInteger(void);
float dbNetMessageFloat(void);
char* dbNetMessageString(void);
void dbNetMessageMemblock(int mbi);
void dbNetMessageImage(int imageindex);
void dbNetMessageBitmap(int bitmapindex);
void dbNetMessageSound(int soundindex);
void dbNetMessageMesh(int meshindex);

int dbNetSessionExists(void);
int dbNetSessionLost(void);
int dbNetGameExists(void);
int dbNetGameLost(void);
int dbNetPlayerCreated(void);
int dbNetPlayerDestroyed(void);
int dbNetGameNowHosting(void);
int dbNetBufferSize(void);
