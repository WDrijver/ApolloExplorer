/*
 * AEStatusIcon.c
 *
 * The server's Workbench AppIcon as a live status display.
 *
 * - An image per state: idle, a client connected, receiving, sending, both,
 *   error (statusicons.h, drawn by Amiga/icons/mkstatusicons.py): GlowIcons
 *   built into the server, so no icon files need to be installed.  Where
 *   they cannot be loaded, the old two-plane image is used for every state
 *   and only the label changes.
 * - The label shows the state and the transfer rate ("In 11.7 MB/s").
 * - The icon only changes by removing it and adding it again: ApolloOS's
 *   workbench.library accepts WBAPPICONA_RenderHook but never draws it, and
 *   WBCTRLA_RedrawAppIcon does nothing there.  So the icon is replaced only
 *   when what it shows changes, and at most once a second (the rate in the
 *   label at most every two seconds).
 * - The transfer code only adds to counters (statusAddBytesIn/Out); the master
 *   task samples them, so the display costs the transfers nothing.
 * - A double-click opens a small status requester in its own process, with a
 *   "Stop server" button.  It used to stop the server at once.
 * - Without the icon (NOICON; the dock of ApolloOS R10 shows that the server
 *   runs) a second start of the server opens that requester (statusShow()).
 */

#include <string.h>
#include <stdio.h>
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <workbench/workbench.h>
#include <workbench/icon.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/wb_protos.h>

#define __NOLIBBASE__
#define ICON_BASE_NAME StatusIconBase
#include <proto/icon.h>

#include "protocolTypes.h"
#ifndef DBGOUT
#define DBGOUT 0
#endif
#include "AEUtil.h"
#include "AEClientThread.h"
#include "AEStatusIcon.h"
#include "AEHintWindow.h"
#include "statusicons.h"
#include "wbicon.h"

extern char g_KeepServerRunning;
extern char g_ShowWBIcon;
extern volatile LONG g_ActiveThreadCount;
extern volatile char g_ClientSeen;

static struct Library *StatusIconBase = NULL;

/* Counters, written by any task.  Each update is a few instructions under
 * Forbid(); the master reads them once a second. */
static volatile ULONG s_BytesIn = 0;
static volatile ULONG s_BytesOut = 0;
static volatile ULONG s_Errors = 0;

/* Totals since the start, kept by the master (64 bit: more than 4 GB). */
static volatile unsigned long long s_TotalIn = 0;
static volatile unsigned long long s_TotalOut = 0;

static struct MsgPort *s_AppIconPort = NULL;
static struct AppIcon *s_AppIcon = NULL;
static struct DiskObject *s_StateIcon[ AES_Count ];

/* The fallback: the old two-plane image, one DiskObject for every state. */
static UWORD *s_PlanarData = NULL;
static struct Image s_PlanarImage;
static struct DiskObject s_PlanarIcon;

/* The label of the icon that is shown, and the next one: Workbench may keep
 * a pointer to the text, so each buffer lives as long as its icon. */
static char s_Label[ 2 ][ 40 ];
static int s_LabelIndex = 0;
static AEStatusState_t s_ShownState = AES_Count;
static char s_ShownText[ 40 ];		/* the label without its padding */

static void statusProcess( void );

/* Sampling */
static ULONG s_LastSampleTick = 0;
static ULONG s_LastChangeTick = 0;
static ULONG s_LastIn = 0, s_LastOut = 0, s_LastErrors = 0;
static ULONG s_LastInTick = 0, s_LastOutTick = 0, s_LastErrorTick = 0;
static ULONG s_RateIn = 0, s_RateOut = 0;
static BOOL s_ErrorSeen = FALSE;

static volatile BOOL s_RequesterOpen = FALSE;
static volatile BOOL s_RequesterToFront = FALSE;
static volatile BOOL s_HintOpen = FALSE;

/* During a big transfer the client threads (priority 8) and the TCP stack (5)
 * keep the 68080 busy.  So the sampling runs in a small process just above the
 * transfers that wakes every 0.2 s, and after it put up a new icon the next
 * transfer thread to pass a chunk sleeps one tick, so the Workbench can draw it. */
static volatile BOOL s_YieldRequest = FALSE;
static volatile BOOL s_StatusProcRunning = FALSE;
#define STATUS_PROC_PRIORITY	9

#define TICKS_PER_SECOND	50
#define SAMPLE_TICKS		TICKS_PER_SECOND		/* look once a second */
#define RATE_LABEL_TICKS	( 3 * TICKS_PER_SECOND )	/* a new rate in the label at most every 3 s */
#define LABEL_WIDTH			14	/* every label padded to this, so the icon does not move */
#define ACTIVE_HOLD_TICKS	( 2 * TICKS_PER_SECOND )	/* keep an arrow lit 2 s after the last bytes */
#define ERROR_HOLD_TICKS	( 10 * TICKS_PER_SECOND )	/* show an error for 10 s */

/*****************************************************************************/

ULONG nowTicks( void )
{
	struct DateStamp ds;
	DateStamp( &ds );
	return (ULONG)ds.ds_Days * ( 24UL * 60 * 60 * TICKS_PER_SECOND )
		 + (ULONG)ds.ds_Minute * ( 60UL * TICKS_PER_SECOND )
		 + (ULONG)ds.ds_Tick;
}

/* The master runs at priority 0 and comes by here about 25 times a second, when
 * it gets the time.  When it didn't for 0.5 s, a transfer is taking it all: new
 * connections waited 6 to 8 s, "Stop server" did nothing and other programs stood
 * still.  The transfer then sleeps a tick at each chunk until the master ran.
 * 0.2 s instead cost 10 % of the upload and 19 % of the download speed, 0.5 s
 * costs 3 and 10 %. */
#define MASTER_STARVED_TICKS	25
static volatile ULONG s_MasterTick = 0;

void statusMasterRuns( void )
{
	s_MasterTick = nowTicks();
}

static void yield( void )
{
	if( s_YieldRequest || nowTicks() - s_MasterTick >= MASTER_STARVED_TICKS )
	{
		s_YieldRequest = FALSE;
		Delay( 1 );
	}
}

void statusAddBytesIn( ULONG bytes )
{
	Forbid(); s_BytesIn += bytes; Permit();
	yield();
}

void statusAddBytesOut( ULONG bytes )
{
	Forbid(); s_BytesOut += bytes; Permit();
	yield();
}

void statusNoteError( void )
{
	Forbid(); s_Errors++; Permit();
}

/*****************************************************************************/

/* "11.7 MB/s", "640 KB/s" */
static void formatRate( char *buffer, size_t size, ULONG bytesPerSecond )
{
	if( bytesPerSecond >= 1024UL * 1024UL )
	{
		ULONG tenths = (ULONG)( ( (unsigned long long)bytesPerSecond * 10 + 524288 ) / 1048576 );
		snprintf( buffer, size, "%lu.%lu MB/s", (unsigned long)( tenths / 10 ), (unsigned long)( tenths % 10 ) );
	}else
	{
		snprintf( buffer, size, "%lu KB/s", (unsigned long)( ( bytesPerSecond + 512 ) / 1024 ) );
	}
}

/* "120.4 MB", "3.1 GB", "512 KB" */
static void formatSize( char *buffer, size_t size, unsigned long long bytes )
{
	if( bytes >= 1024ULL * 1024 * 1024 )
	{
		ULONG tenths = (ULONG)( ( bytes * 10 + 536870912ULL ) >> 30 );
		snprintf( buffer, size, "%lu.%lu GB", (unsigned long)( tenths / 10 ), (unsigned long)( tenths % 10 ) );
	}else if( bytes >= 1024ULL * 1024 )
	{
		ULONG tenths = (ULONG)( ( bytes * 10 + 524288 ) >> 20 );
		snprintf( buffer, size, "%lu.%lu MB", (unsigned long)( tenths / 10 ), (unsigned long)( tenths % 10 ) );
	}else
	{
		snprintf( buffer, size, "%lu KB", (unsigned long)( ( bytes + 512 ) >> 10 ) );
	}
}

/* The number of computers connected: a client may hold several connections
 * (the GUI keeps four open), so count the distinct addresses. */
static ULONG countHosts( void )
{
	ULONG seen[ 32 ];
	ULONG hosts = 0;

	lockClientThreadList();
	ClientThread_t *list = getClientThreadList();
	unlockClientThreadList();
	if( list == NULL ) return 0;

	for( ClientThread_t *node = list->next; node != NULL && node->next != NULL; node = node->next )
	{
		ULONG ip = ( (ULONG)(UBYTE)node->ip[ 0 ] << 24 ) | ( (ULONG)(UBYTE)node->ip[ 1 ] << 16 )
				 | ( (ULONG)(UBYTE)node->ip[ 2 ] << 8 ) | (ULONG)(UBYTE)node->ip[ 3 ];
		ULONG i;
		for( i = 0; i < hosts && seen[ i ] != ip; i++ );
		if( i == hosts && hosts < 32 ) seen[ hosts++ ] = ip;
	}
	freeClientThreadList( list );
	return hosts;
}

/*****************************************************************************/

/* One DiskObject per state, from the .info file built into the server
 * (statusicons.h): written to T:, read with GetDiskObject(), deleted again.
 * Not NewDiskObject() + IconControl(): the AmigaOS 3.9 Workbench that ApolloOS
 * uses refuses such a DiskObject as AppIcon (DupDiskObject() fails on it). */
static struct DiskObject *loadStateIcon( AEStatusState_t state )
{
	if( StatusIconBase == NULL ) return NULL;

	const struct StatusIconFile *file = &statusIconFiles[ state ];
	static const char *const drawers[] = { "T:", "RAM:" };
	for( int d = 0; d < 2; d++ )
	{
		char name[ 64 ], infoName[ 72 ];
		snprintf( name, sizeof( name ), "%sApolloExplorerSrv-%s", drawers[ d ], file->name );
		snprintf( infoName, sizeof( infoName ), "%s.info", name );

		BPTR fh = Open( (CONST_STRPTR)infoName, MODE_NEWFILE );
		if( fh == (BPTR)NULL ) continue;
		LONG written = Write( fh, (APTR)file->data, file->size );
		Close( fh );

		struct DiskObject *icon = NULL;
		if( written == (LONG)file->size )
			icon = GetDiskObject( (STRPTR)name );
		DeleteFile( (CONST_STRPTR)infoName );
		if( icon == NULL ) continue;

		icon->do_CurrentX = NO_ICON_POSITION;
		icon->do_CurrentY = NO_ICON_POSITION;
		return icon;
	}
	dbglog( "[status] Could not load the icon of state %d.\n", state );
	return NULL;
}

static void buildPlanarIcon( void )
{
	UWORD iconWidth = 41;
	UWORD iconHeight = 45;

	s_PlanarData = AllocVec( sizeof( iconData ), MEMF_CHIP|MEMF_CLEAR );
	if( s_PlanarData == NULL ) return;
	memcpy( s_PlanarData, &iconData, sizeof( iconData ) );

	memset( &s_PlanarImage, 0, sizeof( s_PlanarImage ) );
	s_PlanarImage.Width = iconWidth;
	s_PlanarImage.Height = iconHeight;
	s_PlanarImage.Depth = 2;
	s_PlanarImage.PlaneOnOff = 0x0000;
	s_PlanarImage.PlanePick = 0x0003;
	s_PlanarImage.ImageData = s_PlanarData;

	memset( &s_PlanarIcon, 0, sizeof( s_PlanarIcon ) );
	s_PlanarIcon.do_Gadget.Width = iconWidth;
	s_PlanarIcon.do_Gadget.Height = iconHeight;
	s_PlanarIcon.do_Gadget.GadgetRender = &s_PlanarImage;
	s_PlanarIcon.do_CurrentX = NO_ICON_POSITION;
	s_PlanarIcon.do_CurrentY = NO_ICON_POSITION;
}

static struct DiskObject *iconForState( AEStatusState_t state )
{
	if( s_StateIcon[ state ] != NULL ) return s_StateIcon[ state ];
	if( s_PlanarData != NULL ) return &s_PlanarIcon;
	return NULL;
}

/* Replace the AppIcon by one for 'state' with 'label'. */
/* The icon goes to the top right corner of the Workbench screen: the
 * Workbench's own disk icons fill the left side.  The position is that of
 * the image, inside the Workbench backdrop window; the label (LABEL_WIDTH
 * characters, centred under the image) must stay on the screen as well. */
#define ICON_IMAGE_WIDTH	48
#define ICON_MARGIN			8
#define ICON_GAP			5	/* the gap below the title bar (do_CurrentY = ICON_MARGIN / 2) */
#define ICON_OFFSET_X		(-15)	/* measured: ApolloOS R10 default fonts, 1280x720 */

static void placeIcon( struct DiskObject *icon )
{
	LONG x = NO_ICON_POSITION, y = NO_ICON_POSITION;
	struct Screen *screen = LockPubScreen( (CONST_STRPTR)"Workbench" );
	if( screen != NULL )
	{
		LONG labelWidth = (LONG)screen->RastPort.TxWidth * LABEL_WIDTH;
		LONG boxWidth = labelWidth > ICON_IMAGE_WIDTH ? labelWidth : ICON_IMAGE_WIDTH;
		x = screen->Width - ICON_GAP - boxWidth - ICON_OFFSET_X;
		y = ICON_MARGIN / 2;
		if( x < 0 ) x = NO_ICON_POSITION;
		UnlockPubScreen( NULL, screen );
	}
	icon->do_CurrentX = x;
	icon->do_CurrentY = y;
}

static void showIcon( AEStatusState_t state, const char *label )
{
	struct DiskObject *icon = iconForState( state );
	if( icon == NULL || s_AppIconPort == NULL ) return;

	//Centre the text in LABEL_WIDTH characters: the Workbench centres the image
	//over its label, so a label of another width would move the image.
	int next = s_LabelIndex ^ 1;
	int length = strlen( label );
	if( length > LABEL_WIDTH ) length = LABEL_WIDTH;
	int left = ( LABEL_WIDTH - length ) / 2;
	memset( s_Label[ next ], ' ', LABEL_WIDTH );
	memcpy( s_Label[ next ] + left, label, length );
	s_Label[ next ][ LABEL_WIDTH ] = 0;

	if( s_AppIcon != NULL )
	{
		RemoveAppIcon( s_AppIcon );
		s_AppIcon = NULL;
	}
	placeIcon( icon );
	s_AppIcon = AddAppIconA( 0, 0, (STRPTR)s_Label[ next ], s_AppIconPort, (BPTR)NULL, icon, NULL );
	s_LabelIndex = next;
	s_ShownState = state;
	s_YieldRequest = TRUE;
	dbglog( "[status] t=%lu state %d label '%s' appicon %p\n", (unsigned long)nowTicks(), state, label, s_AppIcon );
	if( s_AppIcon == NULL )
	{
		dbglog( "[status] AddAppIcon failed.\n" );
	}
}

/*****************************************************************************/

/* A process of ours.  'running' is TRUE from here until it ends (endChild()). */
static void startChild( const char *name, void (*entry)( void ), volatile BOOL *running, ULONG stack, LONG priority )
{
	struct TagItem tags[] =
	{
		{ NP_StackSize,		stack },
		{ NP_Name,			(ULONG)name },
		{ NP_Entry,			(ULONG)entry },
		{ NP_Priority,		(ULONG)priority },
		{ TAG_DONE, 0UL }
	};
	Forbid();
	*running = TRUE;
	g_ActiveThreadCount++;
	Permit();
	if( CreateNewProc( tags ) == NULL )
	{
		Forbid();
		*running = FALSE;
		g_ActiveThreadCount--;
		Permit();
	}
}

/* The last thing a process of startChild() does.  The Forbid() ends with the
 * process: the master can't unload us before that. */
static void endChild( volatile BOOL *running )
{
	Forbid();
	*running = FALSE;
	g_ActiveThreadCount--;
}

void statusIconInit( void )
{
	s_LastSampleTick = s_LastChangeTick = nowTicks();

	//Without the icon the counters are still sampled, for the requester
	if( !g_ShowWBIcon || ( s_AppIconPort = CreateMsgPort() ) == NULL )
	{
		startChild( "ApolloExplorer status", statusProcess, &s_StatusProcRunning, 8192, STATUS_PROC_PRIORITY );
		return;
	}

	StatusIconBase = OpenLibrary( (CONST_STRPTR)"icon.library", 36 );
	buildPlanarIcon();
	for( int i = 0; i < AES_Count; i++ )
		s_StateIcon[ i ] = loadStateIcon( (AEStatusState_t)i );
	dbglog( "[status] images %s\n", s_StateIcon[ 0 ] ? "from the .info files" : "planar" );

	s_Label[ 0 ][ 0 ] = s_Label[ 1 ][ 0 ] = 0;
	showIcon( AES_Idle, "ApolloExplorer" );
	strcpy( s_ShownText, "ApolloExplorer" );
	startChild( "ApolloExplorer status", statusProcess, &s_StatusProcRunning, 8192, STATUS_PROC_PRIORITY );
}

static void statusIconUpdate( void )
{
	ULONG now = nowTicks();
	ULONG elapsed = now - s_LastSampleTick;
	if( now < s_LastSampleTick ) elapsed = SAMPLE_TICKS;		//midnight or a clock change
	if( elapsed < SAMPLE_TICKS ) return;

	//Sample the counters
	ULONG in = s_BytesIn, out = s_BytesOut, errors = s_Errors;
	ULONG deltaIn = in - s_LastIn, deltaOut = out - s_LastOut;
	Forbid();		//the requester adds these up
	s_TotalIn += deltaIn;
	s_TotalOut += deltaOut;
	s_LastIn = in; s_LastOut = out;
	Permit();
	s_RateIn = (ULONG)( (unsigned long long)deltaIn * TICKS_PER_SECOND / elapsed );
	s_RateOut = (ULONG)( (unsigned long long)deltaOut * TICKS_PER_SECOND / elapsed );
	if( deltaIn ) s_LastInTick = now;
	if( deltaOut ) s_LastOutTick = now;
	if( errors != s_LastErrors ) { s_LastErrorTick = now; s_ErrorSeen = TRUE; }
	s_LastErrors = errors;
	s_LastSampleTick = now;

	if( s_AppIconPort == NULL ) return;

	//The state
	BOOL receiving = s_LastInTick && ( now - s_LastInTick ) < ACTIVE_HOLD_TICKS;
	BOOL sending = s_LastOutTick && ( now - s_LastOutTick ) < ACTIVE_HOLD_TICKS;
	ULONG hosts = countHosts();
	AEStatusState_t state;
	char label[ 40 ];
	char rateIn[ 16 ], rateOut[ 16 ];
	formatRate( rateIn, sizeof( rateIn ), s_RateIn );
	formatRate( rateOut, sizeof( rateOut ), s_RateOut );

	if( s_ErrorSeen && ( now - s_LastErrorTick ) < ERROR_HOLD_TICKS )
	{
		state = AES_Error;
		snprintf( label, sizeof( label ), "Transfer error" );
	}else if( receiving && sending )
	{
		state = AES_Both;
		//"5.0 + 3.1 MB/s" (in + out; the badge shows both arrows): one unit for both
		ULONG tenthsIn = (ULONG)( ( (unsigned long long)s_RateIn * 10 + 524288 ) / 1048576 );
		ULONG tenthsOut = (ULONG)( ( (unsigned long long)s_RateOut * 10 + 524288 ) / 1048576 );
		snprintf( label, sizeof( label ), "%lu.%lu + %lu.%lu MB/s",
				  (unsigned long)( tenthsIn / 10 ), (unsigned long)( tenthsIn % 10 ),
				  (unsigned long)( tenthsOut / 10 ), (unsigned long)( tenthsOut % 10 ) );
	}else if( receiving )
	{
		state = AES_Receiving;
		snprintf( label, sizeof( label ), "In %s", rateIn );
	}else if( sending )
	{
		state = AES_Sending;
		snprintf( label, sizeof( label ), "Out %s", rateOut );
	}else if( hosts > 0 )
	{
		state = AES_Connected;
		if( hosts == 1 )
			snprintf( label, sizeof( label ), "Connected" );
		else
			snprintf( label, sizeof( label ), "Connected: %lu", (unsigned long)hosts );
	}else
	{
		state = AES_Idle;
		snprintf( label, sizeof( label ), "ApolloExplorer" );
	}

	//Held arrow, (nearly) no bytes in this second: keep the label as it is
	if( state == s_ShownState
	 && ( ( state == AES_Receiving && s_RateIn < 1024 ) || ( state == AES_Sending && s_RateOut < 1024 )
	   || ( state == AES_Both && ( s_RateIn < 1024 || s_RateOut < 1024 ) ) ) )
		return;

	if( strcmp( label, s_ShownText ) == 0 && state == s_ShownState ) return;

	//Same state, only a new rate: not more often than every RATE_LABEL_TICKS
	if( state == s_ShownState && ( now - s_LastChangeTick ) < RATE_LABEL_TICKS ) return;

	showIcon( state, label );
	strcpy( s_ShownText, label );
	s_LastChangeTick = now;
}

/* The sampling process: wakes every 0.2 s, at a priority above the transfers. */
static void statusProcess( void )
{
	while( g_KeepServerRunning && s_StatusProcRunning )
	{
		Delay( 10 );
		if( g_KeepServerRunning && s_StatusProcRunning ) statusIconUpdate();
	}
	endChild( &s_StatusProcRunning );
}

/*****************************************************************************/

#define CLIENT_HELP HINT_OPEN "\n" HINT_DOWNLOAD

static BOOL isWindow( struct Window *window )
{
	return window != NULL && window != (struct Window *)1;
}

/* The status requester, in its own process so the master keeps serving. */
static void requesterProcess( void )
{
	char text[ 512 ];
	char total[ 2 ][ 16 ];
	int length = 0;

	//The totals up to the last sample, plus what came after it
	Forbid();
	unsigned long long totalIn = s_TotalIn + (ULONG)( s_BytesIn - s_LastIn );
	unsigned long long totalOut = s_TotalOut + (ULONG)( s_BytesOut - s_LastOut );
	Permit();
	formatSize( total[ 0 ], sizeof( total[ 0 ] ), totalIn );
	formatSize( total[ 1 ], sizeof( total[ 1 ] ), totalOut );

	//Who is connected
	lockClientThreadList();
	UBYTE clients = getClientListSize();
	ClientThread_t *list = getClientThreadList();
	unlockClientThreadList();

	if( clients == 0 )
		length += snprintf( text + length, sizeof( text ) - length, "No clients connected.\n\n" CLIENT_HELP "\n" );
	else
		length += snprintf( text + length, sizeof( text ) - length, "Connected:\n" );
	//One line per computer: the GUI alone keeps four connections open
	if( list != NULL )
	{
		ULONG seen[ 8 ];
		UWORD count[ 8 ];
		int hosts = 0;
		BOOL more = FALSE;
		for( ClientThread_t *node = list->next; node != NULL && node->next != NULL; node = node->next )
		{
			ULONG ip = ( (ULONG)(UBYTE)node->ip[ 0 ] << 24 ) | ( (ULONG)(UBYTE)node->ip[ 1 ] << 16 )
					 | ( (ULONG)(UBYTE)node->ip[ 2 ] << 8 ) | (ULONG)(UBYTE)node->ip[ 3 ];
			int i;
			for( i = 0; i < hosts && seen[ i ] != ip; i++ );
			if( i < hosts ) count[ i ]++;
			else if( hosts < 8 ) { seen[ hosts ] = ip; count[ hosts ] = 1; hosts++; }
			else more = TRUE;
		}
		freeClientThreadList( list );
		for( int i = 0; i < hosts; i++ )
			length += snprintf( text + length, sizeof( text ) - length, "   %lu.%lu.%lu.%lu%s\n",
								(unsigned long)( seen[ i ] >> 24 ), (unsigned long)( ( seen[ i ] >> 16 ) & 255 ),
								(unsigned long)( ( seen[ i ] >> 8 ) & 255 ), (unsigned long)( seen[ i ] & 255 ),
								count[ i ] > 1 ? " (several connections)" : "" );
		if( more ) length += snprintf( text + length, sizeof( text ) - length, "   ...\n" );
	}
	length += snprintf( text + length, sizeof( text ) - length, "\nReceived %s, sent %s since the start.", total[ 0 ], total[ 1 ] );
	if( s_Errors )
		length += snprintf( text + length, sizeof( text ) - length, "\n%lu transfer error%s.", (unsigned long)s_Errors, s_Errors == 1 ? "" : "s" );

	struct EasyStruct easy =
	{
		sizeof( struct EasyStruct ),
		0,
		(UBYTE *)"ApolloExplorer " VERSION_STRING,
		(UBYTE *)"%s",
		(UBYTE *)"Keep running|Stop server"
	};
	APTR args[ 1 ] = { text };

	//BuildEasyRequest + SysReqHandler instead of EasyRequest(): the requester
	//closes by itself when the server is stopped some other way meanwhile.
	struct Window *window = BuildEasyRequestArgs( NULL, &easy, 0, args );
	if( isWindow( window ) )
	{
		LONG result = -2;
		while( g_KeepServerRunning )
		{
			result = SysReqHandler( window, NULL, FALSE );
			if( result != -2 ) break;
			if( s_RequesterToFront )
			{
				s_RequesterToFront = FALSE;
				WindowToFront( window );
				ActivateWindow( window );
			}
			Delay( 5 );
		}
		FreeSysRequest( window );
		if( result == 0 )
		{
			dbglog( "[status] Stop server chosen in the requester.\n" );
			g_KeepServerRunning = 0;	//the master leaves its loop and shuts down
		}
	}

	endChild( &s_RequesterOpen );
}

void statusShow( void )
{
	if( s_RequesterOpen )
	{
		s_RequesterToFront = TRUE;
		return;
	}
	s_RequesterToFront = FALSE;
	startChild( "ApolloExplorer requester", requesterProcess, &s_RequesterOpen, 16384, 0 );
}

BOOL statusClientFound( void )
{
	return g_ClientSeen || countHosts() > 0;
}

/* Until OK, a client, the status requester or the end of the server. */
static BOOL hintKeepOpen( void )
{
	return g_KeepServerRunning && !s_RequesterOpen && !statusClientFound();
}

static void hintProcess( void )
{
	//Without MUI (a bare AmigaOS) a requester with the same text
	if( !hintWindowMUI( hintKeepOpen ) )
	{
		struct EasyStruct easy =
		{
			sizeof( struct EasyStruct ),
			0,
			(UBYTE *)"ApolloExplorer",
			(UBYTE *)"\n" HINT_RUNNING "\n\n" HINT_OPEN "\n\n" HINT_DOWNLOAD "\n",
			(UBYTE *)"OK"
		};
		struct Window *window = BuildEasyRequestArgs( NULL, &easy, 0, NULL );
		if( isWindow( window ) )
		{
			while( hintKeepOpen() && SysReqHandler( window, NULL, FALSE ) == -2 )
				Delay( 5 );
			FreeSysRequest( window );
		}
	}
	endChild( &s_HintOpen );
}

void statusShowHint( void )
{
	if( s_HintOpen || s_RequesterOpen ) return;
	startChild( "ApolloExplorer hint", hintProcess, &s_HintOpen, 65536, 0 );
}

LONG statusAsk( const char *text, const char *buttons )
{
	struct EasyStruct easy =
	{
		sizeof( struct EasyStruct ), 0, (UBYTE *)"ApolloExplorer", (UBYTE *)text, (UBYTE *)buttons
	};
	return EasyRequestArgs( NULL, &easy, NULL, NULL );
}

void statusIconHandleMessages( void )
{
	if( s_AppIconPort == NULL ) return;

	struct AppMessage *message;
	while( ( message = (struct AppMessage *)GetMsg( s_AppIconPort ) ) != NULL )
	{
		//A double-click (no files dropped on the icon) opens the status requester.
		//Files dropped on it are ignored; they used to stop the server.
		BOOL doubleClick = message->am_Type == AMTYPE_APPICON && message->am_NumArgs == 0;
		ReplyMsg( (struct Message *)message );
		if( doubleClick && g_KeepServerRunning ) statusShow();
	}
}

void statusIconCleanup( void )
{
	//Stop the sampling process first (it may be adding an icon): at most 2 s
	if( s_StatusProcRunning )
	{
		s_StatusProcRunning = FALSE;
		for( int i = 0; i < 100; i++ )
		{
			Forbid();
			BOOL gone = ( FindTask( (CONST_STRPTR)"ApolloExplorer status" ) == NULL );
			Permit();
			if( gone ) break;
			Delay( 2 );
		}
	}

	if( s_AppIcon != NULL )
	{
		RemoveAppIcon( s_AppIcon );
		s_AppIcon = NULL;
	}
	if( s_AppIconPort != NULL )
	{
		struct Message *message;
		while( ( message = GetMsg( s_AppIconPort ) ) != NULL ) ReplyMsg( message );
		DeleteMsgPort( s_AppIconPort );
		s_AppIconPort = NULL;
	}
	for( int i = 0; i < AES_Count; i++ )
	{
		if( s_StateIcon[ i ] != NULL ) FreeDiskObject( s_StateIcon[ i ] );
		s_StateIcon[ i ] = NULL;
	}
	if( s_PlanarData != NULL ) FreeVec( s_PlanarData );
	s_PlanarData = NULL;
	if( StatusIconBase != NULL ) CloseLibrary( StatusIconBase );
	StatusIconBase = NULL;
}
