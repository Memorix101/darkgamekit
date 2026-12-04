
// Shading Showcase - the DarkBASIC Professional Basic3D showcase as a Dark GDK program.
// An asteroid flies out of a sky sphere; the number keys switch between the texture
// mapping and shading modes:
// 1 normal texture, 2 light mapping, 3 cube mapping, 4 sphere mapping, 5 detail mapping,
// 6 custom blend mapping, 7 bump mapping, 8 cartoon shading, 9 rainbow shading,
// 0 reflection shading, - shadow shading. The mouse moves the light.

// include Dark GDK header file
#include <DarkGameKit.h>

#include <string>

void DarkGDK ( void )
{
	// standard setup code for all examples
	dbBackdropOff ( );
	dbCLS ( );
	dbSyncOn ( );
	dbSyncRate ( 0 );
	dbHideMouse ( );
	dbSetTextFont ( "arial" );
	dbSetTextSize ( 16 );
	dbSetTextToBold ( );
	dbSetTextTransparent ( );

	// create availability chart
	std::string name [ 12 ];
	dbSetImageColorKey ( 32, 32, 32 );
	dbSetTextSize ( 14 );
	dbCLS ( dbRGB ( 32, 32, 32 ) );
	dbText ( 10, 0, "MODES AVAILABLE" );
	for ( int t = 1; t <= 11; t++ )
	{
		if ( t == 1 )  name [ t ] = "[1] Normal Texture";
		if ( t == 2 )  name [ t ] = "[2] Light Mapping";
		if ( t == 3 )  name [ t ] = "[3] Cube Mapping";
		if ( t == 4 )  name [ t ] = "[4] Sphere Mapping";
		if ( t == 5 )  name [ t ] = "[5] Detail Mapping";
		if ( t == 6 )  name [ t ] = "[6] Custom Blend Mapping";
		if ( t == 7 )  name [ t ] = "[7] Bump Mapping";
		if ( t == 8 )  name [ t ] = "[8] Cartoon Shading";
		if ( t == 9 )  name [ t ] = "[9] Rainbow Shading";
		if ( t == 10 ) name [ t ] = "[0] Reflection Shading";
		if ( t == 11 ) name [ t ] = "[-] Shadow Shading";
		std::string a = "Available";
		if ( t >= 7 && t <= 11 )
		{
			if ( dbGetMaximumVertexShaderVersion ( ) < 1.0f ) a = "Not Available";
			if ( t >= 10 && t <= 11 )
				if ( dbStatistic ( 2 ) == 0 ) a = "Not Available";
		}
		dbText ( 10, t * 12, ( name [ t ] + " " + a ).c_str ( ) );
	}
	dbGetImage ( 31, 0, 0, 256, 256 );
	dbSetTextSize ( 16 );
	dbCLS ( );

	// user prompt
	dbCenterText ( dbScreenWidth ( ) / 2, dbScreenHeight ( ) / 2, "LOADING" );
	dbSync ( );

	// load music
	dbLoadSound ( "space.wav", 1 );
	dbSetSoundVolume ( 1, 1 );
	dbLoopSound ( 1 );

	// load images
	dbSetImageColorKey ( 255, 0, 255 );
	dbLoadImage ( "microid.bmp", 1 );

	// load images (textures)
	dbLoadImage ( "a.bmp", 2 );
	dbLoadImage ( "b.bmp", 3 );
	dbLoadImage ( "c.bmp", 4 );
	dbLoadImage ( "models\\ast4.bmp", 5 );
	dbLoadImage ( "sky\\spacesphere.bmp", 6 );
	dbLoadImage ( "bump.bmp", 7 );
	dbLoadImage ( "shade.bmp", 8 );
	dbLoadImage ( "edge.bmp", 9 );
	dbLoadImage ( "e.bmp", 10 );
	dbLoadImage ( "rainbow.tga", 21 );

	// load sky cube (textures)
	dbLoadImage ( "sky\\am1.bmp", 11 );
	dbLoadImage ( "sky\\am2.bmp", 12 );
	dbLoadImage ( "sky\\am3.bmp", 13 );
	dbLoadImage ( "sky\\am4.bmp", 14 );
	dbLoadImage ( "sky\\am5.bmp", 15 );
	dbLoadImage ( "sky\\am6.bmp", 16 );

	// load sky
	dbSetDir ( "sky" );
	dbLoadObject ( "am.x", 1 );
	dbSetObjectSpecular ( 1, 0 );
	dbSetObject ( 1, 1, 1, 1, 0, 0, 0, 0 );
	dbSetObjectTexture ( 1, 3, 0 );
	dbScaleObject ( 1, 10, 10, 10 );
	dbSetDir ( ".." );

	// load asteroid model
	dbSetDir ( "models" );
	dbLoadObject ( "ast4.x", 2 );
	dbSetObjectSpecular ( 2, 0 );
	dbRotateObject ( 2, 270, 0, 0 );
	dbScaleObject ( 2, 5, 5, 5 );
	dbSetDir ( ".." );

	// reflection plane
	dbMakeObjectPlain ( 3, 300, 300 );
	dbPositionObject ( 3, 0, -50, 0 );
	dbSetObjectSpecular ( 3, 0 );
	dbHideObject ( 3 );

	// set camera
	dbAutoCamOff ( );
	dbSetCameraRange ( 1, 10000 );
	dbPositionCamera ( 0, 0, -200 );
	dbPointCamera ( 0, 0, 0 );
	dbSetPointLight ( 0, 0, 300, 0 );

	// load microid sprite animation
	float sprx [ 51 ], spry [ 51 ], sprs [ 51 ];
	for ( int t = 1; t <= 48; t++ )
	{
		sprx [ t ] = (float) dbRnd ( 640 );
		sprs [ t ] = 5 + ( dbRnd ( 50 ) / 10.0f );
		spry [ t ] = (float) dbRnd ( dbScreenHeight ( ) );
	}
	dbSprite ( 1, 0, 0, 1 );
	dbSetSprite ( 1, 0, 1 );
	dbSizeSprite ( 1, 128, 8 );
	dbSetSpriteAlpha ( 1, 32 );

	// sprite info panel
	dbSprite ( 50, 0, 0, 31 );
	dbSetSprite ( 50, 0, 1 );

	// first effect
	dbSetSphereMappingOn ( 2, 6 );
	std::string desc = "4. Sphere Mapping";
	float distance = 5.0f;
	int mode = 0;
	float wob = 0.0f, ax = 0.0f, ay = 0.0f, az = 0.0f;

	while ( LoopGDK ( ) )
	{
		// control effects
		std::string k = dbInKey ( );
		if ( !k.empty ( ) )
		{
			mode = 1 + ( k [ 0 ] - '1' );
			if ( k == "0" ) mode = 10;
			if ( k == "-" ) mode = 11;
			if ( mode == 1 )  { dbTextureObject ( 2, 5 ); dbHideObject ( 3 ); dbColorObject ( 3, dbRGB ( 255, 255, 255 ) ); desc = name [ 1 ]; }
			if ( mode == 2 )  { dbSetLightMappingOn ( 2, 2 ); desc = name [ 2 ]; }
			if ( mode == 3 )  { dbSetCubeMappingOn ( 2, 11, 12, 13, 14, 15, 16 ); desc = name [ 3 ]; }
			if ( mode == 4 )  { dbSetSphereMappingOn ( 2, 6 ); desc = name [ 4 ]; }
			if ( mode == 5 )  { dbSetDetailMappingOn ( 2, 3 ); desc = name [ 5 ]; }
			if ( mode == 6 )  { dbSetBlendMappingOn ( 2, 4, 10 ); desc = name [ 6 ]; }
			if ( mode == 7 )  { dbSetBumpMappingOn ( 2, 7 ); desc = name [ 7 ]; }
			if ( mode == 8 )  { dbSetCartoonShadingOn ( 2, 8, 9 ); desc = name [ 8 ]; }
			if ( mode == 9 )  { dbSetRainbowShadingOn ( 2, 21 ); desc = name [ 9 ]; }
			if ( mode == 10 ) { dbSetReflectionShadingOn ( 3 ); dbShowObject ( 3 ); desc = name [ 10 ]; }
			if ( mode == 11 ) { dbColorObject ( 3, dbRGB ( 255, 255, 255 ) ); dbSetShadowShadingOn ( 2 ); dbShowObject ( 3 ); desc = name [ 11 ]; }
		}

		// control light position using the mouse
		dbPositionLight ( 0, (float) dbMouseX ( ) - 320, 240 - (float) dbMouseY ( ), -300 );

		// rotate sky
		dbYRotateObject ( 1, dbWrapValue ( dbObjectAngleY ( 1 ) + 0.01f ) );

		// wobble reflection plane for effect
		wob = dbWrapValue ( wob + 1 );
		dbRotateObject ( 3, 90 + 180 + dbSin ( wob ) * 10, wob, dbCos ( wob ) * 5 );
		dbPositionObject ( 3, 0, -50 + ( dbSin ( wob ) * 10 ), 0 );

		// rotate asteroid
		ay = dbWrapValue ( ay + 0.10f );
		ax = dbWrapValue ( ax + 0.03f );
		az = dbWrapValue ( az + 0.01f );
		dbRotateObject ( 2, ax, ay, az );
		dbScaleObject ( 2, distance, distance, distance );
		distance = distance + 0.04f;
		if ( distance > 149.99f ) distance = 150.0f;

		// music volume
		int mvol = (int) ( 70 + ( ( distance / 150.0f ) * 30 ) );
		dbSetSoundVolume ( 1, mvol );

		// paste many microids
		if ( mode != 11 )
		{
			for ( int t = 1; t <= 48; t++ )
			{
				dbSetSpriteAlpha ( 1, 10 + t );
				float sx = 10 * sprs [ t ];
				float sy = sprs [ t ] * 1.0f;
				if ( sx < 128 ) sx = 128;
				if ( sy < 8 ) sy = 8;
				dbSizeSprite ( 1, (int) sx, (int) sy );
				dbPasteSprite ( 1, (int) sprx [ t ], (int) spry [ t ] );
				sprx [ t ] += sprs [ t ] * 2;
				if ( sprx [ t ] > dbScreenWidth ( ) + 64 )
				{
					sprx [ t ] = -64;
					spry [ t ] = (float) dbRnd ( dbScreenHeight ( ) );
				}
			}
		}

		// show framerate
		dbText ( 20, dbScreenHeight ( ) - 40, desc.c_str ( ) );
		std::string fps = "DBPro Fps: " + std::to_string ( dbScreenFPS ( ) );
		dbText ( dbScreenWidth ( ) - 20 - dbTextWidth ( fps.c_str ( ) ), dbScreenHeight ( ) - 40, fps.c_str ( ) );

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
