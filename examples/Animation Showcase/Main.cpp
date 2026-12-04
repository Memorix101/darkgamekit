
// Animation Showcase - the DarkBASIC Professional animation example as a Dark GDK program.
// A video plays into an image that textures a room, a sphere and eight cubes.

// include Dark GDK header file
#include <DarkGameKit.h>

#include <cmath>

void DarkGDK ( void )
{
	// standard setup code for all examples
	dbSyncOn         ( );
	dbSyncRate       ( 60 );
	dbColorBackdrop  ( dbRGB ( 0, 128, 0 ) );
	dbSetTextFont    ( "arial" );
	dbSetTextSize    ( 20 );
	dbSetTextToBold  ( );
	dbSetTextTransparent ( );

	// produce title
	dbInk        ( dbRGB ( 0, 0, 0 ), 0 );
	dbCenterText ( ( dbScreenWidth ( ) / 2 ) + 1, 7, "Full Animation Support" );
	dbInk        ( dbRGB ( 255, 255, 255 ), 0 );
	dbCenterText ( dbScreenWidth ( ) / 2, 6, "Full Animation Support" );

	// load animation and set up
	dbLoadAnimation ( "avi\\demo1.avi", 1 );

	// set animation to loop
	dbPlayAnimationToImage ( 1, 1, 0, 0, dbAnimationWidth ( 1 ), dbAnimationHeight ( 1 ) );
	dbLoopAnimation        ( 1 );

	// create models for 3D animation effect
	dbMakeObjectBox   ( 1, 350, 350, 1000 );
	dbScaleObject     ( 1, 100, 100, -100 );
	dbSetObject       ( 1, 1, 0, 0, 0, 0, 0, 0 );
	dbTextureObject   ( 1, 1 );
	dbMakeObjectSphere ( 2, 50 );
	dbTextureObject   ( 2, 1 );
	dbSetSphereMappingOn ( 2, 1 );
	for ( int t = 0; t <= 7; t++ )
	{
		dbMakeObjectCube ( 3 + t, 25 );
		dbTextureObject  ( 3 + t, 1 );
	}

	float a = 0.0f;

	// main loop
	while ( LoopGDK ( ) )
	{
		// 3D effects
		a = dbWrapValue ( a - 4 );
		dbScaleObject ( 2, 100 + dbCos ( a ) * 25, 100 + dbSin ( a ) * 25, 100 );
		for ( int t = 0; t <= 7; t++ )
		{
			float b = dbWrapValue ( a + ( t * 45 ) );
			dbPositionObject ( 3 + t, dbCos ( b ) * 40, dbSin ( b ) * 30, dbSin ( b ) * 40 );
			if ( t == 0 || t == 3 || t == 6 ) dbXRotateObject ( 3 + t, dbWrapValue ( dbObjectAngleX ( 3 + t ) + 2 ) );
			if ( t == 1 || t == 4 || t == 7 ) dbYRotateObject ( 3 + t, dbWrapValue ( dbObjectAngleY ( 3 + t ) + 2 ) );
			if ( t == 2 || t == 5 )           dbZRotateObject ( 3 + t, dbWrapValue ( dbObjectAngleZ ( 3 + t ) + 2 ) );
		}
		dbPositionCamera ( dbCos ( a ) * 10, dbSin ( a ) * 10, -100 );
		dbPointCamera    ( 0, 0, 0 );

		// show buttons
		int over = 0;
		for ( int but = 1; but <= 3; but++ )
		{
			for ( int high = 0; high <= 1; high++ )
			{
				int bx = 0, by = 0;
				if ( high == 0 ) { dbInk ( dbRGB ( 20, 20, 20 ), 0 ); bx = 1; by = 1; }
				if ( high == 1 ) dbInk ( dbRGB ( 200, 200, 255 ), 0 );
				if ( high == 1 && dbMouseY ( ) > 420 && dbMouseY ( ) < 460 )
				{
					if ( but == 1 && std::abs ( dbMouseX ( ) - 170 ) < 50 ) { dbInk ( dbRGB ( 255, 255, 255 ), 0 ); over = 1; }
					if ( but == 2 && std::abs ( dbMouseX ( ) - 320 ) < 50 ) { dbInk ( dbRGB ( 255, 255, 255 ), 0 ); over = 2; }
					if ( but == 3 && std::abs ( dbMouseX ( ) - 470 ) < 50 ) { dbInk ( dbRGB ( 255, 255, 255 ), 0 ); over = 3; }
				}
				const char* label = but == 1 ? "STOP" : but == 2 ? "PLAY" : "EXIT";
				dbCenterText ( 320 + bx + ( ( but - 2 ) * 150 ), 420 + by, label );
			}
		}

		// controls
		if ( dbMouseClick ( ) == 1 )
		{
			if ( over == 1 ) dbPauseAnimation  ( 1 );
			if ( over == 2 ) dbResumeAnimation ( 1 );
			if ( over == 3 ) return;
		}

		// update screen
		dbSync ( );
	}
}

int main ( void )
{
	StartGDK ( );
	DarkGDK ( );
	return 0;
}
