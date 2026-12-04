#pragma once
#include "DGKBase.h"

// drawing (to the current bitmap, in the ink colour)
void dbText(int x, int y, const std::string& text);
void dbCenterText(int x, int y, const std::string& text);

// font settings
void dbSetTextFont(const std::string& font);                // system font name ("Arial") or font file
void dbSetTextFont(const std::string& font, int charset);
void dbSetTextSize(int size);
void dbSetTextOpaque(void);
void dbSetTextTransparent(void);
inline void dbSetTextToOpaque(void) { dbSetTextOpaque(); }
inline void dbSetTextToTransparent(void) { dbSetTextTransparent(); }
void dbSetTextToNormal(void);
void dbSetTextToItalic(void);
void dbSetTextToBold(void);
void dbSetTextToBoldItalic(void);
void dbSetTextColor(int iAlpha, int iRed, int iGreen, int iBlue);
void dbPerformChecklistForFonts(void);
inline void dbPerformCheckListForFonts(void) { dbPerformChecklistForFonts(); }
int dbTextBackgroundType(void);
char* dbTextFont(void);
int dbTextSize(void);
int dbTextStyle(void);
int dbTextWidth(const std::string& text);
int dbTextHeight(const std::string& text);
inline int dbGetTextWidth(const std::string& text) { return dbTextWidth(text); }
inline int dbGetTextHeight(const std::string& text) { return dbTextHeight(text); }

// strings. Returned pointers stay valid until 16 further string results have been returned.
int dbAsc(const std::string& text);
char* dbBin(int value);
char* dbChr(int value);
char* dbHex(int value);
char* dbLeft(const std::string& text, int count);
int dbLen(const std::string& text);
char* dbLower(const std::string& text);
char* dbMid(const std::string& text, int position);     // the single character at the 1-based position
char* dbRight(const std::string& text, int count);
char* dbStr(int value);
char* dbStr(float value);
char* dbStr(float value, int decimals);
char* dbStr(double value);
char* dbStr(long long value);
inline char* dbStrDouble(double value) { return dbStr(value); }
char* dbUpper(const std::string& text);
float dbVal(const std::string& text);
inline float dbValF(const std::string& text) { return dbVal(text); }
long long dbValR(const std::string& text);
char* dbSpaces(int count);
void dbAppend(char* szDestination, const char* szSource);       // strcat; szDestination must be large enough
void dbReverse(char* szText);                                    // in place
void dbReverse(std::string& text);
int dbFindFirstChar(const std::string& source, const std::string& character); // 1-based, 0 if not found
int dbFindLastChar(const std::string& source, const std::string& character);
int dbFindSubString(const std::string& source, const std::string& text);
int dbCompareCase(const std::string& a, const std::string& b);               // 1 if equal (case-sensitive)
char* dbFirstToken(const std::string& source, const std::string& delimiters);
char* dbNextToken(const std::string& delimiters);

// DarkBASIC spellings
inline char* dbBin$(int value) { return dbBin(value); }
inline char* dbChr$(int value) { return dbChr(value); }
inline char* dbHex$(int value) { return dbHex(value); }
inline char* dbLeft$(const std::string& text, int count) { return dbLeft(text, count); }
inline char* dbLower$(const std::string& text) { return dbLower(text); }
inline char* dbMid$(const std::string& text, int position) { return dbMid(text, position); }
inline char* dbRight$(const std::string& text, int count) { return dbRight(text, count); }
inline char* dbStr$(int value) { return dbStr(value); }
inline char* dbStr$(float value) { return dbStr(value); }
inline char* dbStr$(float value, int decimals) { return dbStr(value, decimals); }
inline char* dbStr$(double value) { return dbStr(value); }
inline char* dbUpper$(const std::string& text) { return dbUpper(text); }
inline char* dbSpace$(int count) { return dbSpaces(count); }
inline char* dbSpace(int count) { return dbSpaces(count); }
inline char* dbTextFont$(void) { return dbTextFont(); }
inline char* dbFirstToken$(const std::string& source, const std::string& delimiters) { return dbFirstToken(source, delimiters); }
inline char* dbNextToken$(const std::string& delimiters) { return dbNextToken(delimiters); }
