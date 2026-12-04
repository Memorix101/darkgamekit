#pragma once
// Animation: video files played on the screen or into an image (DarkGDK's DirectShow
// commands). MPEG-1 and classic AVI decode on every platform, other formats through the
// system's decoders on Windows (see DGKVideo.h). There is no DVD playback: DVD animations
// report that no disc is present, as DBPro does without a drive.
#include "DGKBase.h"

struct IMediaSeeking; // DirectShow; DarkGameKit has none, so it is always null
typedef double REFTIME;

void dbLoadAnimation ( const char* szFilename, int iIndex );
void dbDeleteAnimation ( int animindex );
void dbPlayAnimation ( int animindex );
void dbPlayAnimation ( int animindex, int x1, int y1 );
void dbPlayAnimation ( int animindex, int x1, int y1, int x2, int y2 );
void dbPlayAnimationToImage ( int animindex, int imageindex, int x1, int y1, int x2, int y2 );
void dbPlayAnimationToBitmap ( int animindex, int bitmapindex, int x1, int y1, int x2, int y2 );
void dbLoopAnimationToBitmap ( int animindex, int bitmapindex, int x1, int y1, int x2, int y2 );
void dbStopAnimation ( int animindex );
void dbPauseAnimation ( int animindex );
void dbResumeAnimation ( int animindex );
void dbLoopAnimation ( int animindex );
void dbPlaceAnimation ( int animindex, int x1, int y1, int x2, int y2 );
void dbSetAnimationVolume ( int animindex, int ivolume );
void dbSetAnimationSpeed ( int animindex, int ispeed );

int dbAnimationExist ( int animindex );
int dbAnimationPlaying ( int animindex );
int dbAnimationPaused ( int animindex );
int dbAnimationLooping ( int animindex );
int dbAnimationPositionX ( int animindex );
int dbAnimationPositionY ( int animindex );
int dbAnimationWidth ( int animindex );
int dbAnimationHeight ( int animindex );
int dbAnimationVolume ( int animindex );
int dbAnimationSpeed ( int animindex );

void dbLoadDVDAnimation ( int animindex );
void dbSetDVDChapter ( int animindex, int iTitle, int iChapterNumber );
int dbTotalDVDChapters ( int animindex, int iTitle );

long long dbGetAnimationPosition ( int AnimIndex );     // 100 ns units, as DirectShow's
long long dbGetAnimationStopPosition ( int AnimIndex );
REFTIME dbGetAnimationStopTime ( int AnimIndex );        // seconds
IMediaSeeking* dbGetAnimationMediaSeeking ( int AnimIndex );

void dbPreventTextureLock ( bool bDoNotLock );           // true freezes the pictures (they stop updating)
void dbUpdateAllAnimation ( void );                      // dbSync calls it
