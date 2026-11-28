/**
    netest -- render the chain offline and write a PNG.

    "It compiled" is not evidence that a four-stage quantising chain does what
    the comments claim. So the harness builds a headless GL 4.1 core context,
    drives the real NESolume class through the real FFGL entry sequence, and
    writes out the frame.

    The default test picture is chosen to make wrong answers visible rather
    than to look nice. A hue-by-brightness field shows what every palette does
    with colours it does not have; overlapping discs cross attribute-cell
    boundaries, which is where clash either happens or does not; a grey ramp
    shows the quantisation levels and what dither does between them; a
    single-pixel checkerboard shows whether the downsample is an average or a
    lucky point sample. A photograph would hide every one of those.

        netest --list
        netest --out /tmp/frame.png --width 1280 --height 720
        netest --set "Console=1" --set "Attribute Clash=1" --frames 5
*/

#include "NESolume.h"

#include <OpenGL/OpenGL.h>
#include <OpenGL/gl3.h>
#include <zlib.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

// The Amiga checks live in amiga_checks.cpp.
int runAmigaCheck( const std::string& which, int w, int h );
int runAmigaNames( NESolume& plugin );
int runAmigaParams( NESolume& plugin );

namespace
{
//---------------------------------------------------------------------------
// A PNG writer. zlib ships with the OS, so this is a few chunk headers and a
// CRC rather than a dependency.
//---------------------------------------------------------------------------
void putU32( std::vector< unsigned char >& out, uint32_t value )
{
	out.push_back( static_cast< unsigned char >( value >> 24 ) );
	out.push_back( static_cast< unsigned char >( value >> 16 ) );
	out.push_back( static_cast< unsigned char >( value >> 8 ) );
	out.push_back( static_cast< unsigned char >( value ) );
}

void putChunk( std::vector< unsigned char >& out, const char* type, const std::vector< unsigned char >& data )
{
	putU32( out, static_cast< uint32_t >( data.size() ) );
	const size_t start = out.size();
	out.insert( out.end(), type, type + 4 );
	out.insert( out.end(), data.begin(), data.end() );
	uLong crc = crc32( 0L, Z_NULL, 0 );
	crc = crc32( crc, out.data() + start, static_cast< uInt >( 4 + data.size() ) );
	putU32( out, static_cast< uint32_t >( crc ) );
}

bool writePng( const std::string& path, int width, int height, const std::vector< unsigned char >& rgba )
{
	std::vector< unsigned char > raw;
	raw.reserve( static_cast< size_t >( height ) * ( 1 + static_cast< size_t >( width ) * 4 ) );
	for( int y = 0; y < height; ++y )
	{
		raw.push_back( 0 );//filter: none
		const unsigned char* row = rgba.data() + static_cast< size_t >( y ) * width * 4;
		raw.insert( raw.end(), row, row + static_cast< size_t >( width ) * 4 );
	}

	uLongf compressedSize = compressBound( static_cast< uLong >( raw.size() ) );
	std::vector< unsigned char > compressed( compressedSize );
	if( compress2( compressed.data(), &compressedSize, raw.data(), static_cast< uLong >( raw.size() ), 6 ) != Z_OK )
		return false;
	compressed.resize( compressedSize );

	std::vector< unsigned char > png = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };

	std::vector< unsigned char > ihdr;
	putU32( ihdr, static_cast< uint32_t >( width ) );
	putU32( ihdr, static_cast< uint32_t >( height ) );
	ihdr.push_back( 8 );//bit depth
	ihdr.push_back( 6 );//truecolour with alpha
	ihdr.push_back( 0 );
	ihdr.push_back( 0 );
	ihdr.push_back( 0 );
	putChunk( png, "IHDR", ihdr );
	putChunk( png, "IDAT", compressed );
	putChunk( png, "IEND", {} );

	FILE* file = fopen( path.c_str(), "wb" );
	if( file == nullptr )
		return false;
	const size_t written = fwrite( png.data(), 1, png.size(), file );
	fclose( file );
	return written == png.size();
}

//---------------------------------------------------------------------------
// The test picture.
//---------------------------------------------------------------------------
/// Writes with y measured from the top, which is how the pattern below is
/// described and how the PNG will be read. GL puts row zero at the bottom of a
/// texture, so the row index is flipped here rather than leaving a flip
/// somewhere in the middle of the chain where it would be a permanent trap.
void setPixel( std::vector< unsigned char >& image, int width, int height, int x, int y, float r, float g, float b )
{
	const size_t i = ( static_cast< size_t >( height - 1 - y ) * width + x ) * 4;
	image[ i + 0 ] = static_cast< unsigned char >( std::lround( std::fmin( std::fmax( r, 0.0f ), 1.0f ) * 255.0f ) );
	image[ i + 1 ] = static_cast< unsigned char >( std::lround( std::fmin( std::fmax( g, 0.0f ), 1.0f ) * 255.0f ) );
	image[ i + 2 ] = static_cast< unsigned char >( std::lround( std::fmin( std::fmax( b, 0.0f ), 1.0f ) * 255.0f ) );
	image[ i + 3 ] = 255;
}

/// A uniform field. Nothing to look at, but it is the only way to measure what
/// the chain does to overall level, and a palette-legality check wants a known
/// single answer.
std::vector< unsigned char > buildFlatPicture( int width, int height, float level )
{
	std::vector< unsigned char > image( static_cast< size_t >( width ) * height * 4, 0 );
	for( int y = 0; y < height; ++y )
		for( int x = 0; x < width; ++x )
			setPixel( image, width, height, x, y, level, level, level );
	return image;
}

void hsvToRgb( float h, float s, float v, float& r, float& g, float& b )
{
	const float c = v * s;
	const float hp = h * 6.0f;
	const float x = c * ( 1.0f - std::fabs( std::fmod( hp, 2.0f ) - 1.0f ) );
	const float m = v - c;
	float rr = 0.0f, gg = 0.0f, bb = 0.0f;
	if( hp < 1.0f )      { rr = c; gg = x; }
	else if( hp < 2.0f ) { rr = x; gg = c; }
	else if( hp < 3.0f ) { gg = c; bb = x; }
	else if( hp < 4.0f ) { gg = x; bb = c; }
	else if( hp < 5.0f ) { rr = x; bb = c; }
	else                 { rr = c; bb = x; }
	r = rr + m;
	g = gg + m;
	b = bb + m;
}

std::vector< unsigned char > buildTestPicture( int width, int height )
{
	std::vector< unsigned char > image( static_cast< size_t >( width ) * height * 4, 0 );

	const int hueEnd   = height * 45 / 100;
	const int discEnd  = height * 70 / 100;
	const int rampEnd  = height * 85 / 100;

	for( int y = 0; y < height; ++y )
	{
		for( int x = 0; x < width; ++x )
		{
			const float u = static_cast< float >( x ) / static_cast< float >( width );

			if( y < hueEnd )
			{
				//Hue across, brightness down: every palette has to answer for
				//every colour at every level. Where a palette is sparse the
				//field posterises into its real entries; where dither works it
				//breaks the banding up.
				const float v = 1.0f - 0.85f * static_cast< float >( y ) / static_cast< float >( hueEnd );
				float r, g, b;
				hsvToRgb( u, 0.9f, v, r, g, b );
				setPixel( image, width, height, x, y, r, g, b );
			}
			else if( y < discEnd )
			{
				//Three saturated discs overlapping on a mid grey. Their edges
				//cross attribute cells at every possible phase, which is where
				//clash either recolours them or does not.
				const float bandY = ( static_cast< float >( y - hueEnd ) / static_cast< float >( discEnd - hueEnd ) - 0.5f ) * 2.0f;
				float r = 0.45f, g = 0.45f, b = 0.45f;
				const struct { float cx, cr, cg, cb; } discs[ 3 ] = {
					{ 0.35f, 0.9f, 0.1f, 0.1f },
					{ 0.50f, 0.1f, 0.8f, 0.15f },
					{ 0.65f, 0.15f, 0.2f, 0.9f },
				};
				for( const auto& d : discs )
				{
					const float dx = ( u - d.cx ) * ( static_cast< float >( width ) / static_cast< float >( discEnd - hueEnd ) );
					if( dx * dx + bandY * bandY < 0.8f )
					{
						r = d.cr;
						g = d.cg;
						b = d.cb;
					}
				}
				setPixel( image, width, height, x, y, r, g, b );
			}
			else if( y < rampEnd )
			{
				//A grey ramp: the quantisation levels, and what dither does
				//between them.
				setPixel( image, width, height, x, y, u, u, u );
			}
			else
			{
				//Single-pixel checkerboard on the left, wider stripes on the
				//right: does the downsample average, or point-sample and
				//flicker?
				if( u < 0.5f )
				{
					const bool on = ( ( x + y ) & 1 ) == 0;
					const float v = on ? 0.9f : 0.1f;
					setPixel( image, width, height, x, y, v, v, v );
				}
				else
				{
					const bool on = ( x / 3 ) % 2 == 0;
					setPixel( image, width, height, x, y, on ? 0.9f : 0.1f, on ? 0.2f : 0.7f, 0.3f );
				}
			}
		}
	}

	return image;
}

//---------------------------------------------------------------------------
CGLContextObj createContext()
{
	//NETEST_RENDERER=software asks for Apple's software renderer by id, on a
	//Mac that has a GPU. It is what a GPU-less CI runner falls back to, so a
	//check that fails only in CI can be reproduced here (wipe's switch).
	const char* rendererChoice = std::getenv( "NETEST_RENDERER" );
	if( rendererChoice != nullptr && std::strcmp( rendererChoice, "software" ) == 0 )
	{
		const CGLPixelFormatAttribute generic[] = {
			kCGLPFAOpenGLProfile, static_cast< CGLPixelFormatAttribute >( kCGLOGLPVersion_GL4_Core ),
			kCGLPFARendererID, static_cast< CGLPixelFormatAttribute >( kCGLRendererGenericFloatID ),
			kCGLPFAColorSize, static_cast< CGLPixelFormatAttribute >( 24 ),
			kCGLPFAAlphaSize, static_cast< CGLPixelFormatAttribute >( 8 ),
			static_cast< CGLPixelFormatAttribute >( 0 )
		};
		CGLPixelFormatObj format = nullptr;
		GLint formatCount        = 0;
		if( CGLChoosePixelFormat( generic, &format, &formatCount ) != kCGLNoError || format == nullptr )
			return nullptr;
		CGLContextObj context = nullptr;
		const CGLError error  = CGLCreateContext( format, nullptr, &context );
		CGLDestroyPixelFormat( format );
		if( error != kCGLNoError )
			return nullptr;
		CGLSetCurrentContext( context );
		std::fprintf( stderr, "netest: NETEST_RENDERER=software, Apple's software renderer\n" );
		return context;
	}

	//Accelerated first; fall back so the harness still runs somewhere without a
	//GPU, where it will at least prove the shaders compile.
	const CGLPixelFormatAttribute accelerated[] = {
		kCGLPFAOpenGLProfile, static_cast< CGLPixelFormatAttribute >( kCGLOGLPVersion_GL4_Core ),
		kCGLPFAAccelerated,
		kCGLPFAColorSize, static_cast< CGLPixelFormatAttribute >( 24 ),
		kCGLPFAAlphaSize, static_cast< CGLPixelFormatAttribute >( 8 ),
		static_cast< CGLPixelFormatAttribute >( 0 )
	};
	const CGLPixelFormatAttribute software[] = {
		kCGLPFAOpenGLProfile, static_cast< CGLPixelFormatAttribute >( kCGLOGLPVersion_GL4_Core ),
		kCGLPFAColorSize, static_cast< CGLPixelFormatAttribute >( 24 ),
		kCGLPFAAlphaSize, static_cast< CGLPixelFormatAttribute >( 8 ),
		static_cast< CGLPixelFormatAttribute >( 0 )
	};

	CGLPixelFormatObj format = nullptr;
	GLint formatCount = 0;
	if( CGLChoosePixelFormat( accelerated, &format, &formatCount ) != kCGLNoError || format == nullptr )
	{
		if( CGLChoosePixelFormat( software, &format, &formatCount ) != kCGLNoError || format == nullptr )
			return nullptr;
	}

	CGLContextObj context = nullptr;
	const CGLError error = CGLCreateContext( format, nullptr, &context );
	CGLDestroyPixelFormat( format );
	if( error != kCGLNoError )
		return nullptr;

	CGLSetCurrentContext( context );
	return context;
}

//---------------------------------------------------------------------------
// Parameter automation for --pipe.
//
// A plain text file of `frame  Parameter Name  value` lines. Values are held
// before the first key and after the last, and linearly interpolated between,
// which is all a demo reel needs and keeps the whole automation of a video
// readable in one screen of text:
//
//     0     Block Glitch   0.0
//     120   Block Glitch   0.6
//     180   Block Glitch   0.0
//---------------------------------------------------------------------------
using Track = std::vector< std::pair< int, float > >;

std::map< std::string, Track > loadScript( const std::string& path, std::string& error )
{
	std::map< std::string, Track > tracks;
	std::ifstream file( path );
	if( !file )
	{
		error = "cannot open " + path;
		return tracks;
	}

	std::string line;
	int lineNumber = 0;
	while( std::getline( file, line ) )
	{
		++lineNumber;
		const size_t hash = line.find( '#' );
		if( hash != std::string::npos )
			line.erase( hash );
		std::istringstream in( line );

		int frame = 0;
		if( !( in >> frame ) )
			continue;//blank or comment

		//The name is everything up to the last token, because parameters have
		//spaces in them and the value never does.
		std::vector< std::string > words;
		std::string word;
		while( in >> word )
			words.push_back( word );
		if( words.size() < 2 )
		{
			error = path + ":" + std::to_string( lineNumber ) + ": expected `frame Parameter Name value`";
			return {};
		}

		const float value = std::strtof( words.back().c_str(), nullptr );
		words.pop_back();
		std::string name = words.front();
		for( size_t i = 1; i < words.size(); ++i )
			name += " " + words[ i ];

		tracks[ name ].emplace_back( frame, value );
	}

	for( auto& entry : tracks )
		std::sort( entry.second.begin(), entry.second.end() );
	return tracks;
}

float valueAt( const Track& track, int frame )
{
	if( track.empty() )
		return 0.0f;
	if( frame <= track.front().first )
		return track.front().second;
	if( frame >= track.back().first )
		return track.back().second;

	for( size_t i = 1; i < track.size(); ++i )
	{
		if( frame <= track[ i ].first )
		{
			const auto& a = track[ i - 1 ];
			const auto& b = track[ i ];
			const float span = static_cast< float >( b.first - a.first );
			const float t = span > 0.0f ? ( static_cast< float >( frame - a.first ) / span ) : 1.0f;
			return a.second + ( b.second - a.second ) * t;
		}
	}
	return track.back().second;
}

bool readExactly( void* into, size_t bytes )
{
	unsigned char* p = static_cast< unsigned char* >( into );
	size_t got = 0;
	while( got < bytes )
	{
		const size_t n = fread( p + got, 1, bytes - got, stdin );
		if( n == 0 )
			return false;//clean EOF, or a short final frame we cannot use
		got += n;
	}
	return true;
}

//---------------------------------------------------------------------------
/// Prove a Glitch Rate change does not re-roll the machine's luck.
///
/// The tick either side of the change is read directly rather than comparing
/// rendered frames: the content of a glitch is random, so two frames differ
/// whether or not the tick moved, and a rendered comparison could not tell the
/// two apart. The number says it outright.
///
/// Needs no GL, so it runs ahead of the context.
//---------------------------------------------------------------------------
int runGlitchTest()
{
	int failures = 0;

	auto check = [ &failures ]( const char* what, double got, double want, double tol ) {
		const bool ok = std::fabs( got - want ) <= tol;
		std::printf( "glitch %-40s got=%-14.2f want=%-14.2f %s\n", what, got, want, ok ? "ok" : "FAILED" );
		if( !ok )
			++failures;
	};

	NESolume plugin;
	plugin.SetClockScaleForTest( 1.0 );//seconds, said out loud rather than inferred

	// By display name, as everything else in this harness does: the PT_ enum is
	// private to the plugin and the name is the host's own handle on the control.
	unsigned int rateIndex = 0;
	bool found             = false;
	for( unsigned int i = 0; i < plugin.GetNumParams(); ++i )
	{
		const char* name = plugin.GetParamName( i );
		if( name != nullptr && std::string( name ) == "Glitch Rate" )
		{
			rateIndex = i;
			found     = true;
			break;
		}
	}
	if( !found )
	{
		std::fprintf( stderr, "glitch: no parameter named 'Glitch Rate'\n" );
		return 1;
	}

	// An hour in, which is where the old arithmetic hurt most.
	float seconds = 3600.0f;

	// Untouched, this must be exactly the old expression -- that is what keeps
	// tools/sweep.py and every rendered-frame comparison measuring the same
	// thing they measured before.
	check( "untouched == floor( time * rateHz )", plugin.GlitchTickForTest( seconds ),
	       std::floor( seconds * plugin.GetFloatParameter( rateIndex ) * 18.0f ), 0.5 );

	const float rates[] = { 0.10f, 0.95f, 0.00f, 0.40f };
	for( const float rate : rates )
	{
		const float before = plugin.GlitchTickForTest( seconds );

		// The same instant, a new rate: nothing about the clock has moved, so
		// the machine's luck may not change either.
		plugin.SetFloatParameter( rateIndex, rate );
		check( "a Rate change does not re-roll the glitch",
		       plugin.GlitchTickForTest( seconds ), before, 0.5 );

		// And then it must actually tick at the new rate. Within one tick, and
		// that slack is real rather than sloppy: the count is floored, so a
		// second at 7.2 ticks per second advances either 7 or 8 depending on
		// where in the current tick the second happened to start.
		const float resumed = plugin.GlitchTickForTest( seconds );
		seconds += 1.0f;
		check( "  and ticks at the new rate afterwards",
		       plugin.GlitchTickForTest( seconds ) - resumed,
		       static_cast< double >( rate ) * 18.0, 1.0 );
	}

	std::printf( "%s\n", failures == 0 ? "glitch: all ok" : "glitch: FAILURES" );
	return failures == 0 ? 0 : 1;
}

void usage()
{
	std::printf(
		"netest -- render the NESolume chain to a PNG, or over a video stream\n"
		"\n"
		"  --out PATH        where to write (default /tmp/nesolume.png)\n"
		"  --width N         output width (default 1280)\n"
		"  --height N        output height (default 720)\n"
		"  --frames N        frames to run before capturing (default 5)\n"
		"  --time T          host seconds the first of them is at (default 0); Resolume's\n"
		"                    clock is not small: Arena 7.29 on macOS sent 88,113 s\n"
		"                    a minute after it launched\n"
		"  --unwrapped-clock negative control: hand the shaders the raw glitch key\n"
		"                    and time, as 1.1.1 did (tools/late_clock.py must fail)\n"
		"  --set \"Name=V\"    set a parameter by its display name, 0..1\n"
		"  --alpha           keep the alpha channel instead of compositing on black\n"
		"  --flat V          render a uniform field at level V instead of the test card\n"
		"  --measure         print the mean RGB of the middle of the picture\n"
		"  --list            print every parameter and its default, then exit\n"
		"  --glitch          a Glitch Rate change does not re-roll the machine's luck\n"
		"  --size WxH        output size, for the checks below and for a render\n"
		"\n"
		"  The Amiga (Console = Amiga, v1.1.0). Each renders through the real plugin:\n"
		"  --ham-edge        a hard edge takes exactly 3 pixels to arrive, 1 onto a register\n"
		"  --ham-optimal     the per-line DP's error equals exhaustive search, lengths 1..6\n"
		"  --ehb             every pixel is a register or one shifted right a bit per gun\n"
		"  --palette         every pixel is 12-bit in every mode, faults on; HAM lines legal\n"
		"  --lace            alternate lines change on alternate fields; a one-line detail\n"
		"                    flickers at half the field rate; the flicker fixer removes it\n"
		"  --negative        each of the four checks above FAILS on a perturbed model\n"
		"  --ham-cost        what the CPU encoder costs, per frame\n"
		"  --names           every parameter has a unique Resolume address\n"
		"  --params          the parameter table, in oxbow probe's shape (tools/compat.py)\n"
		"  NETEST_RENDERER=software  Apple's software renderer, what a GPU-less CI runner gets\n"
		"\n"
		"  --pipe            read raw RGBA frames from stdin, write them to stdout,\n"
		"                    so real footage can be put through the chain:\n"
		"                      ffmpeg -i in.mov -f rawvideo -pix_fmt rgba - \\\n"
		"                        | netest --pipe --width 1920 --height 1080 \\\n"
		"                        | ffmpeg -f rawvideo -pix_fmt rgba -s 1920x1080 -i - out.mov\n"
		"  --script PATH     parameter automation for --pipe (see loadScript)\n"
		"  --fps N           frame rate the automation and the glitch clock run at\n" );
}
} // namespace

int main( int argc, char** argv )
{
	std::string outputPath = "/tmp/nesolume.png";
	int width = 1280;
	int height = 720;
	int frames = 5;
	double startTime = 0.0;
	bool unwrappedClock = false;
	bool keepAlpha = false;
	bool listOnly = false;
	bool glitchOnly = false;
	std::string amigaCheck;
	bool namesOnly  = false;
	bool paramsOnly = false;
	bool measure = false;
	bool pipeMode = false;
	float flatLevel = -1.0f;
	std::string scriptPath;
	double fps = 30.0;
	std::vector< std::pair< std::string, float > > overrides;

	for( int i = 1; i < argc; ++i )
	{
		const std::string arg = argv[ i ];
		auto next = [ & ]() -> std::string { return i + 1 < argc ? argv[ ++i ] : std::string(); };

		if( arg == "--out" )
			outputPath = next();
		else if( arg == "--width" )
			width = std::atoi( next().c_str() );
		else if( arg == "--height" )
			height = std::atoi( next().c_str() );
		else if( arg == "--frames" )
			frames = std::atoi( next().c_str() );
		else if( arg == "--time" )
			startTime = std::strtod( next().c_str(), nullptr );
		else if( arg == "--unwrapped-clock" )
			unwrappedClock = true;
		else if( arg == "--alpha" )
			keepAlpha = true;
		else if( arg == "--measure" )
			measure = true;
		else if( arg == "--pipe" )
			pipeMode = true;
		else if( arg == "--script" )
			scriptPath = next();
		else if( arg == "--fps" )
			fps = std::strtod( next().c_str(), nullptr );
		else if( arg == "--flat" )
			flatLevel = std::strtof( next().c_str(), nullptr );
		else if( arg == "--list" )
			listOnly = true;
		else if( arg == "--glitch" )
			glitchOnly = true;
		else if( arg == "--ham-edge" || arg == "--ham-optimal" || arg == "--ehb" || arg == "--palette" || arg == "--lace"
		         || arg == "--negative" || arg == "--ham-cost" )
			amigaCheck = arg;
		else if( arg == "--names" )
			namesOnly = true;
		else if( arg == "--params" )
			paramsOnly = true;
		else if( arg == "--size" )
		{
			const std::string size = next();
			if( std::sscanf( size.c_str(), "%dx%d", &width, &height ) != 2 )
			{
				std::fprintf( stderr, "netest: --size wants WxH, got '%s'\n", size.c_str() );
				return 2;
			}
		}
		else if( arg == "--set" )
		{
			const std::string assignment = next();
			const size_t equals = assignment.rfind( '=' );
			if( equals == std::string::npos )
			{
				std::fprintf( stderr, "netest: --set wants Name=Value, got '%s'\n", assignment.c_str() );
				return 2;
			}
			overrides.emplace_back( assignment.substr( 0, equals ),
			                        std::strtof( assignment.substr( equals + 1 ).c_str(), nullptr ) );
		}
		else if( arg == "--help" || arg == "-h" )
		{
			usage();
			return 0;
		}
		else
		{
			std::fprintf( stderr, "netest: unknown argument '%s'\n", arg.c_str() );
			usage();
			return 2;
		}
	}

	if( width <= 0 || height <= 0 || frames <= 0 )
	{
		std::fprintf( stderr, "netest: width, height and frames must all be positive\n" );
		return 2;
	}

	NESolume plugin;

	//The names come from the plugin's own declaration rather than from a table
	//here, so a parameter that is renamed or reordered cannot leave the harness
	//quietly setting the wrong one.
	auto indexOfParameter = [ & ]( const std::string& name ) -> int {
		for( unsigned int i = 0; i < plugin.GetNumParams(); ++i )
		{
			const char* declared = plugin.GetParamName( i );
			if( declared != nullptr && name == declared )
				return static_cast< int >( i );
		}
		return -1;
	};

	// Ahead of the GL context on purpose: this one needs no GPU, so it still
	// runs on a machine that cannot make a context at all.
	if( glitchOnly )
		return runGlitchTest();
	if( namesOnly )
		return runAmigaNames( plugin );
	if( paramsOnly )
		return runAmigaParams( plugin );
	if( !amigaCheck.empty() && amigaCheck == "--ham-optimal" )
		return runAmigaCheck( amigaCheck, width, height );//no GL at all

	if( listOnly )
	{
		for( unsigned int i = 0; i < plugin.GetNumParams(); ++i )
			std::printf( "%2u  %-20s %.3f\n", i, plugin.GetParamName( i ), plugin.GetFloatParameter( i ) );
		return 0;
	}

	for( const auto& override : overrides )
	{
		const int index = indexOfParameter( override.first );
		if( index < 0 )
		{
			std::fprintf( stderr, "netest: no parameter named '%s' (try --list)\n", override.first.c_str() );
			return 2;
		}
		plugin.SetFloatParameter( static_cast< unsigned int >( index ), override.second );
	}
	if( unwrappedClock )
		plugin.SetNegativeForTest( NESolume::Negative::UnwrappedClock );

	CGLContextObj context = createContext();
	if( context == nullptr )
	{
		std::fprintf( stderr, "netest: could not create an OpenGL 4.1 core context\n" );
		return 1;
	}

	if( !amigaCheck.empty() )
	{
		std::printf( "GL %s / %s\n", glGetString( GL_VERSION ), glGetString( GL_RENDERER ) );
		const int result = runAmigaCheck( amigaCheck, width, height );
		CGLSetCurrentContext( nullptr );
		CGLDestroyContext( context );
		return result;
	}

	//In pipe mode stdout carries the video, so everything conversational has to
	//go to stderr or it ends up inside a frame.
	std::fprintf( pipeMode ? stderr : stdout, "GL %s / %s\n",
	              glGetString( GL_VERSION ), glGetString( GL_RENDERER ) );

	//Input picture.
	const std::vector< unsigned char > picture = flatLevel >= 0.0f
	                                                 ? buildFlatPicture( width, height, flatLevel )
	                                                 : buildTestPicture( width, height );
	GLuint inputTexture = 0;
	glGenTextures( 1, &inputTexture );
	glBindTexture( GL_TEXTURE_2D, inputTexture );
	glTexImage2D( GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, picture.data() );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
	glBindTexture( GL_TEXTURE_2D, 0 );

	//Somewhere to put the result: this is the host's framebuffer as far as the
	//plugin is concerned.
	GLuint outputTexture = 0;
	GLuint outputFBO = 0;
	glGenTextures( 1, &outputTexture );
	glBindTexture( GL_TEXTURE_2D, outputTexture );
	glTexImage2D( GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
	glBindTexture( GL_TEXTURE_2D, 0 );

	glGenFramebuffers( 1, &outputFBO );
	glBindFramebuffer( GL_FRAMEBUFFER, outputFBO );
	glFramebufferTexture2D( GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, outputTexture, 0 );
	if( glCheckFramebufferStatus( GL_FRAMEBUFFER ) != GL_FRAMEBUFFER_COMPLETE )
	{
		std::fprintf( stderr, "netest: output framebuffer is incomplete\n" );
		return 1;
	}

	FFGLViewportStruct viewport = { 0, 0, static_cast< FFUInt32 >( width ), static_cast< FFUInt32 >( height ) };
	if( plugin.InitGL( &viewport ) != FF_SUCCESS )
	{
		std::fprintf( stderr, "netest: InitGL failed -- see the diagnostics log for which shader\n" );
		return 1;
	}

	FFGLTextureStruct inputStruct = {};
	inputStruct.Width = inputStruct.HardwareWidth = static_cast< FFUInt32 >( width );
	inputStruct.Height = inputStruct.HardwareHeight = static_cast< FFUInt32 >( height );
	inputStruct.Handle = inputTexture;
	FFGLTextureStruct* inputs[ 1 ] = { &inputStruct };

	ProcessOpenGLStruct process = {};
	process.numInputTextures = 1;
	process.inputTextures = inputs;
	process.HostFBO = outputFBO;

	if( pipeMode )
	{
		//A reader that goes away (`| head -c 1`, a killed ffmpeg) must end this
		//with the short-write message and exit 1, not SIGPIPE's silent 141.
		std::signal( SIGPIPE, SIG_IGN );

		std::map< std::string, Track > tracks;
		if( !scriptPath.empty() )
		{
			std::string error;
			tracks = loadScript( scriptPath, error );
			if( !error.empty() )
			{
				std::fprintf( stderr, "netest: %s\n", error.c_str() );
				return 2;
			}
			//Fail on a name that does not exist rather than silently animating
			//nothing for forty seconds.
			for( const auto& entry : tracks )
			{
				if( indexOfParameter( entry.first ) < 0 )
				{
					std::fprintf( stderr, "netest: script names '%s', which is not a parameter (try --list)\n",
					              entry.first.c_str() );
					return 2;
				}
			}
		}

		const size_t frameBytes = static_cast< size_t >( width ) * height * 4;
		std::vector< unsigned char > in( frameBytes );
		std::vector< unsigned char > flip( frameBytes );
		std::vector< unsigned char > out( frameBytes );
		const size_t rowBytes = static_cast< size_t >( width ) * 4;

		long frame = 0;
		while( readExactly( in.data(), frameBytes ) )
		{
			//ffmpeg hands over top-down rows; GL wants the bottom row first.
			//The two flips do not cancel out, because the effect is not
			//vertically symmetric once the raster does not divide the height.
			for( int y = 0; y < height; ++y )
				std::memcpy( flip.data() + static_cast< size_t >( y ) * rowBytes,
				             in.data() + static_cast< size_t >( height - 1 - y ) * rowBytes, rowBytes );

			glBindTexture( GL_TEXTURE_2D, inputTexture );
			glTexSubImage2D( GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, flip.data() );
			glBindTexture( GL_TEXTURE_2D, 0 );

			for( const auto& entry : tracks )
				plugin.SetFloatParameter( static_cast< unsigned int >( indexOfParameter( entry.first ) ),
				                          valueAt( entry.second, static_cast< int >( frame ) ) );

			plugin.SetClockScaleForTest( 1.0 );//seconds, said out loud rather than inferred
			plugin.SetTime( static_cast< double >( frame ) / fps );
			glBindFramebuffer( GL_FRAMEBUFFER, outputFBO );
			glViewport( 0, 0, width, height );
			glClearColor( 0.0f, 0.0f, 0.0f, 0.0f );
			glClear( GL_COLOR_BUFFER_BIT );
			if( plugin.ProcessOpenGL( &process ) != FF_SUCCESS )
			{
				std::fprintf( stderr, "netest: ProcessOpenGL failed on frame %ld\n", frame );
				return 1;
			}

			glPixelStorei( GL_PACK_ALIGNMENT, 1 );
			glReadPixels( 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, flip.data() );
			for( int y = 0; y < height; ++y )
				std::memcpy( out.data() + static_cast< size_t >( y ) * rowBytes,
				             flip.data() + static_cast< size_t >( height - 1 - y ) * rowBytes, rowBytes );

			if( fwrite( out.data(), 1, frameBytes, stdout ) != frameBytes )
			{
				std::fprintf( stderr, "netest: short write on frame %ld\n", frame );
				return 1;
			}
			++frame;
		}

		fflush( stdout );
		std::fprintf( stderr, "netest: %ld frames through the chain\n", frame );
		plugin.DeInitGL();
		CGLSetCurrentContext( nullptr );
		CGLDestroyContext( context );
		return 0;
	}

	//Run a few frames rather than one, so the glitch clock has somewhere to
	//have ticked from. Time comes from the counter, not the clock, so two runs
	//of the harness produce identical pixels.
	for( int frame = 0; frame < frames; ++frame )
	{
		plugin.SetClockScaleForTest( 1.0 );//seconds, said out loud rather than inferred
		plugin.SetTime( startTime + static_cast< double >( frame ) / 60.0 );
		glBindFramebuffer( GL_FRAMEBUFFER, outputFBO );
		glViewport( 0, 0, width, height );
		glClearColor( 0.0f, 0.0f, 0.0f, 0.0f );
		glClear( GL_COLOR_BUFFER_BIT );
		if( plugin.ProcessOpenGL( &process ) != FF_SUCCESS )
		{
			std::fprintf( stderr, "netest: ProcessOpenGL failed on frame %d\n", frame );
			return 1;
		}
	}

	std::vector< unsigned char > pixels( static_cast< size_t >( width ) * height * 4 );
	glBindFramebuffer( GL_FRAMEBUFFER, outputFBO );
	glPixelStorei( GL_PACK_ALIGNMENT, 1 );
	glReadPixels( 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data() );

	const GLenum error = glGetError();
	if( error != GL_NO_ERROR )
		std::fprintf( stderr, "netest: GL error 0x%04x during render\n", error );

	//GL hands back bottom-up; PNG wants top-down.
	std::vector< unsigned char > flipped( pixels.size() );
	const size_t stride = static_cast< size_t >( width ) * 4;
	for( int y = 0; y < height; ++y )
		std::memcpy( flipped.data() + static_cast< size_t >( y ) * stride,
		             pixels.data() + static_cast< size_t >( height - 1 - y ) * stride, stride );

	//The plugin outputs premultiplied alpha, so the colour is already the
	//over-black composite. Flattening is just a matter of forcing alpha opaque.
	if( !keepAlpha )
	{
		for( size_t i = 3; i < flipped.size(); i += 4 )
			flipped[ i ] = 255;
	}

	if( measure )
	{
		//The middle half only, matching the sibling harnesses; nothing here
		//vignettes, but a measurement protocol shared across the fleet is
		//worth more than the extra area.
		double sum[ 3 ] = { 0.0, 0.0, 0.0 };
		size_t counted = 0;
		for( int y = height / 4; y < height * 3 / 4; ++y )
		{
			for( int x = width / 4; x < width * 3 / 4; ++x )
			{
				const size_t i = ( static_cast< size_t >( y ) * width + x ) * 4;
				sum[ 0 ] += flipped[ i + 0 ];
				sum[ 1 ] += flipped[ i + 1 ];
				sum[ 2 ] += flipped[ i + 2 ];
				++counted;
			}
		}
		const double n = static_cast< double >( counted ) * 255.0;
		std::printf( "mean RGB %.4f %.4f %.4f\n", sum[ 0 ] / n, sum[ 1 ] / n, sum[ 2 ] / n );
	}

	if( !writePng( outputPath, width, height, flipped ) )
	{
		std::fprintf( stderr, "netest: could not write %s\n", outputPath.c_str() );
		return 1;
	}

	std::printf( "wrote %s (%dx%d, %d frames)\n", outputPath.c_str(), width, height, frames );

	plugin.DeInitGL();
	glDeleteFramebuffers( 1, &outputFBO );
	glDeleteTextures( 1, &outputTexture );
	glDeleteTextures( 1, &inputTexture );
	CGLSetCurrentContext( nullptr );
	CGLDestroyContext( context );
	return 0;
}
