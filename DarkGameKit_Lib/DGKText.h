#pragma once
#include "DGKBase.h"

// drawing
void dbText(int x, int y, const std::string& text);
void dbCenterText(int x, int y, const std::string& text);

// font settings
void dbSetTextFont(const std::string& font);
void dbSetTextFont(const std::string& font, int charset);
void dbSetTextSize(int size);
void dbSetTextOpaque(void);
void dbSetTextTransparent(void);
void dbSetTextToNormal(void);
void dbSetTextToItalic(void);
void dbSetTextToBold(void);
void dbSetTextToBoldItalic(void);
void dbPerformCheckListForFonts(void);
int dbTextBackgroundType(void);
char* dbTextFont$(void);
int dbTextSize(void);
int dbTextStyle(void);
int dbTextWidth(const std::string& text);
int dbTextHeight(const std::string& text);

// strings. Returned pointers stay valid until 16 further string results have been returned.
int dbAsc(const std::string& text);
char* dbBin$(int value);
char* dbChr$(int value);
char* dbHex$(int value);
char* dbLeft$(const std::string& text, int value);
int dbLen(const std::string& text);
char* dbLower$(const std::string& text);
char* dbMid$(const std::string& text, int value);
char* dbRight$(const std::string& text, int value);
char* dbStr$(int value);
char* dbStr$(float value);
char* dbUpper$(const std::string& text);
float dbVal(const std::string& text);
char* dbSpace$(int space);
