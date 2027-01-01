#define DBGOUT 0

#include <sys/types.h>
#include <dos/dos.h>            /* SIGBREAKF_CTRL_C */
#include <clib/dos_protos.h>
#include <clib/exec_protos.h>
#include <clib/wb_protos.h>
#include <clib/icon_protos.h>
#include <workbench/startup.h>
#include <workbench/workbench.h>
#include <sys/ioctl.h>
#include <errno.h>

#include "protocolTypes.h"
#include "protocol.h"
#include "AETypes.h"
#include "AEUtil.h"
#include "AEClientThread.h"
#include "AEDiscoveryThread.h"
#include "AEStatusIcon.h"

UBYTE *ver = "\0$VER: ApolloExplorerSrv " VERSION_STRING " (01.01.2027)";

struct Library *SocketBase = NULL;

char *__stdiowin = "NIL:";	//What libnix opens as stdin/stdout for a start from an icon: no CON: window, the server prints nothing there

/*****************************************************************************/

#include <proto/exec.h>
#define __BSDSOCKET_NOLIBBASE__
#include <proto/bsdsocket.h>

char g_KeepServerRunning = 1;

/* Number of spawned child processes (client threads + discovery thread) that are
 * currently alive.  The master must not return from main() — which lets the CLI
 * unload our seglist — until this reaches 0, otherwise children still executing
 * code in that seglist crash/hang.  Incremented by the master when a child is
 * spawned, decremented by the child itself as its very last act. */
volatile LONG g_ActiveThreadCount = 0;

char* g_MessagePortName __attribute((aligned(4))) = MASTER_MSGPORT_NAME;
struct MsgPort *g_AEServerMessagePort = NULL;
char g_ShowWBIcon = 1;
char g_FromWorkbench = 0;		//Started from its icon (or the dock), not from a Shell
char g_UseArgsName = 0;
char g_ArgsName[32] = { 0 };

/*****************************************************************************/

/*
 * Wait for ONE specific message to come back on 'replyPort', for at most
 * 'timeoutTicks' (1 tick = 1/50 s).  Returns TRUE if the expected ack arrived,
 * FALSE on timeout.  'replyPort' MUST be a private port dedicated to the
 * handshake so no unrelated command can be mistaken for the ack.
 */
static BOOL waitForAck( struct MsgPort *replyPort, struct Message *expected, ULONG timeoutTicks )
{
	while( timeoutTicks > 0 )
	{
		struct Message *m = GetMsg( replyPort );
		if( m != NULL )
		{
			if( m == expected )
				return TRUE;					//Our ack: done
			if( m->mn_ReplyPort != NULL && m->mn_Node.ln_Type == NT_MESSAGE )
				ReplyMsg( m );					//Someone else's: don't strand them
			continue;
		}
		Delay( 1 );							//20 ms
		timeoutTicks--;
	}
	return FALSE;							//Timed out
}

/*****************************************************************************/

//Answer everything on the message port.  Used while shutting down: the port is still
//public then, and an ApolloExplorerTool that wrote to it waited for ever.
static void answerWaitingMessages( void )
{
	struct Message *message;
	while( g_AEServerMessagePort != NULL && ( message = GetMsg( g_AEServerMessagePort ) ) )
	{
		if( message->mn_ReplyPort == g_AEServerMessagePort )
			continue;
		if( message->mn_ReplyPort != NULL && message->mn_Node.ln_Type == NT_MESSAGE )
		{
			message->mn_Node.ln_Type = NT_REPLYMSG;
			ReplyMsg( message );
		}
	}
}

//Messages before the server serves: the port is there, so that a second start finds it
static void answerEarlyMessages( void )
{
	struct Message *message;
	while( ( message = GetMsg( g_AEServerMessagePort ) ) )
	{
		struct AEMessage *aeMsg = (struct AEMessage *)message;
		if( aeMsg->messageType == AEM_Shutdown ) g_KeepServerRunning = 0;
		if( aeMsg->messageType == AEM_ShowStatus ) aeMsg->port = 1;
		if( message->mn_ReplyPort != NULL && message->mn_Node.ln_Type == NT_MESSAGE )
		{
			message->mn_Node.ln_Type = NT_REPLYMSG;
			ReplyMsg( message );
		}
	}
}

//Make our public port, unless there is one: two servers took each other's connections
static BOOL addMasterPort( void )
{
	BOOL added = FALSE;
	Forbid();
	if( FindPort( (STRPTR)g_MessagePortName ) == NULL )
	{
		AddPort( g_AEServerMessagePort );
		added = TRUE;
	}
	Permit();
	return added;
}

//Ask the server that runs to show its status window.  FALSE: it didn't, because
//there is none, it is shutting down, or it is older than 1.5.4.
static BOOL showRunningServer( void )
{
	static struct MsgPort *silent = NULL;	//This one didn't answer: don't ask it again
	BOOL found = FALSE, shown = FALSE;
	struct MsgPort *replyPort = CreateMsgPort();
	struct AEMessage *message = AllocVec( sizeof( *message ), MEMF_PUBLIC|MEMF_CLEAR );

	if( replyPort != NULL && message != NULL )
	{
		message->messageType = AEM_ShowStatus;
		message->msg.mn_Length = sizeof( *message );
		message->msg.mn_ReplyPort = replyPort;
		message->msg.mn_Node.ln_Type = NT_MESSAGE;
		Forbid();
		struct MsgPort *port = FindPort( (STRPTR)g_MessagePortName );
		if( port != NULL && port != silent )
		{
			PutMsg( port, (struct Message *)message );
			found = TRUE;
		}
		Permit();
		if( found )
		{
			if( !waitForAck( replyPort, (struct Message *)message, 100 ) )
			{
				//An older server never answers this one.  Both stay allocated, and
				//a late answer signals nobody: we may be gone by then.
				replyPort->mp_Flags = PA_IGNORE;
				silent = port;
				return FALSE;
			}
			shown = message->port == 1;
		}
	}
	if( message != NULL ) FreeVec( message );
	if( replyPort != NULL ) DeleteMsgPort( replyPort );
	return shown;
}

//Started from an icon: NOICON is a tool type then.  The name and the rest are
//read by the discovery thread.
static void readToolTypes( struct WBStartup *startup )
{
	if( startup == NULL || startup->sm_NumArgs < 1 ) return;

	BPTR oldDir = CurrentDir( startup->sm_ArgList[ 0 ].wa_Lock );
	struct DiskObject *icon = GetDiskObject( (STRPTR)startup->sm_ArgList[ 0 ].wa_Name );
	if( icon != NULL )
	{
		if( FindToolType( (CONST_STRPTR *)icon->do_ToolTypes, (STRPTR)"NOICON" ) ) g_ShowWBIcon = 0;
		FreeDiskObject( icon );
	}
	CurrentDir( oldDir );
}

//A problem at the start: in the Shell that started us, or in a requester
static void tell( const char *text )
{
	if( g_FromWorkbench )
		statusAsk( text, "OK" );
	else
		printf( "%s\n", text );
}

#define ARGS_TEMPLATE "NAME/K,NOICON/s"
BOOL readArguments( )
{
	LONG result[2] = { 0, 0 };
	struct RDArgs *rdargs;
	
	//Get the string supplied at execution
	STRPTR cmdLineArgs = GetArgStr();
	if( cmdLineArgs == NULL )
	{
		dbglog( "No command line arguments found.\n" );
		return FALSE;
	}

	//Parse the command line arguments
	if (rdargs = (struct RDArgs *)ReadArgs(ARGS_TEMPLATE, result, NULL))
	{
		//Get the arguments we need
		if( result[0] )
		{
			dbglog( "Read Name [%s] from command line arguments.\n", (char*)result[ 0 ]);
			g_UseArgsName = 1;
			strcpy( g_ArgsName, (char*)result[ 0 ] );
		}
		if( (BOOL)result[1] )
		{
			dbglog( "Disabling workbench icon.\n");
			g_ShowWBIcon = 0;
		}
		return TRUE;
	}
	else
	{
		printf( "Failed to read command line arguments.\n" );
		return FALSE;
	}

	FreeArgs(rdargs);

	return TRUE;
}

int main(int argc, char *argv[])
{
	dbglog( "starting ApolloExplorer Version: %s\n", VERSION_STRING );

	struct sockaddr_in addr __attribute__((aligned(4)));
	//SOCKET s = 0;
	SOCKET serverSocket __attribute__((aligned(4))) = -1;
	int res = 0;
	int result = 0;

	//We want to do at least a few attempts to start this
	//Maybe the TCP/Stack is starting in the back ground
	//and we need to give it a few seconds to start
	int numberOfRestartAttempts = 15;

	//Read the arguments passed at the CMD, or the tool types of the icon
	g_FromWorkbench = ( argc == 0 );
	if( g_FromWorkbench )
		readToolTypes( (struct WBStartup *)argv );
	else
		readArguments();

	//A second start from an icon shows the status of the server that runs
	if( g_FromWorkbench && showRunningServer() ) return 0;

	//Create a message port so we can send the socket handles to child processes
	dbglog( "[master] Creating message port %s.\n", g_MessagePortName );
	g_AEServerMessagePort = CreateMsgPort();
	if( g_AEServerMessagePort == NULL )
	{
		dbglog( "Failed to create message port.\n" );
		return 1;
	}
	g_AEServerMessagePort->mp_Node.ln_Name = g_MessagePortName;
	g_AEServerMessagePort->mp_Node.ln_Pri = 0;

	//A server that is shutting down gets 12 s to finish
	for( int i = 0; !addMasterPort(); i++ )
	{
		//Several clicks while the old server stops: one of them became the new server
		if( g_FromWorkbench && i % 5 == 4 && showRunningServer() )
		{
			DeleteMsgPort( g_AEServerMessagePort );
			g_AEServerMessagePort = NULL;
			return 0;
		}
		if( i == 60 )
		{
			DeleteMsgPort( g_AEServerMessagePort );
			g_AEServerMessagePort = NULL;
			tell( "ApolloExplorer server is already running." );
			return 5;
		}
		Delay( 10 );
	}
	dbglog( "[master] Master Message Port: 0x%08x\n", (unsigned int)g_AEServerMessagePort );

	//Initialise the client thread list
	initialiseClientThreadList();

	//Somebody who clicked an icon waits for an answer: ask sooner
	if( g_FromWorkbench ) numberOfRestartAttempts = 5;
	while( g_KeepServerRunning )
	{
		for( int i = 0; i < numberOfRestartAttempts && g_KeepServerRunning; i++ )
		{
			dbglog( "Opening bsdsocket.library.\n" );
			if( (SocketBase = OpenLibrary("bsdsocket.library", 4 )))
				break;
			dbglog( "No TCP/IP Stack running!  Will retry in 2 seconds.\n" );
			for( int t = 0; t < 20 && g_KeepServerRunning; t++ )
			{
				Delay( 5 );
				answerEarlyMessages();
			}
		}
		if( SocketBase || !g_KeepServerRunning || !g_FromWorkbench ) break;
		if( statusAsk( "ApolloExplorer needs a network, and none is running.\nStart the network first.", "Try again|Cancel" ) != 1 )
			break;
	}

	//Did we open the bsdsocket library successfully?
	if( !SocketBase )
	{
		dbglog( "Failed to open bsdsocket.library.  Is the TCP Stack running?.\n" );
		result = 1;
		goto shutdown;
	}

	dbglog( "Opening socket.\n" );
	serverSocket = socket(AF_INET, SOCK_STREAM, 0);
	if(serverSocket == SOCKET_ERROR)
	{
		dbglog( "socket error\n" );
		goto startfailed;
	}

	dbglog( "Setting re-useaddress socket options.\n" );
	int yes = 1;
	res = setsockopt(serverSocket, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
	if(res == SOCKET_ERROR)
	{
		dbglog("setsockopt error\n");
		goto startfailed;
	}

	//Set non-blocking on the server socket
	yes = 1;
	dbglog( "Setting non-blocking socket options.\n" );
	if( IoctlSocket( serverSocket, FIONBIO, &yes) < 0 )
	{
		dbglog( "Unable to set non-blocking on the server socket.\n" );
	}


	dbglog( "Binding to port %d\n", MAIN_LISTEN_PORTNUMBER );
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = INADDR_ANY;
	addr.sin_port = htons(MAIN_LISTEN_PORTNUMBER);
	res = bind(serverSocket, (struct sockaddr *)&addr, sizeof(addr));
	if(res == SOCKET_ERROR)
	{
		dbglog( "bind error\n" );
		goto startfailed;
	}

	dbglog( "Listening on port.\n" );
	res = listen(serverSocket, 10);
	if(res == SOCKET_ERROR)
	{
		dbglog( "listen error\n" );
		goto startfailed;
	}

	//The main loop polls the (non-blocking) server socket with accept() and the message port,
	//with Delay() in between - see the loop below for why there is no WaitSelect() here.

	//The Workbench AppIcon: a live status display (AEStatusIcon.c)
	statusIconInit();

	//Start announcing our presence on the network
	startDiscoveryThread();

	//Started from an icon: 6 s for a client to show up (the app asks for servers
	//every 2 s), then tell where to find it
	//The clock, not a count of Delay( 1 ): that takes longer than a tick
	BOOL hintWaiting = g_FromWorkbench;
	ULONG hintStart = nowTicks();

	//Start listening for new connections
	while( g_KeepServerRunning )
	{
		//We don't want 100% CPU usage.  One tick (20 ms) instead of five: a new
		//connection (every acp or ash call) waited 50 ms on average here before
		//it was even accepted.  An accept() that finds nobody costs next to nothing.
		Delay( 1 );
		statusMasterRuns();

		//Last-resort exit: allow CTRL-C / Break <task> to bring the server down
		//cleanly even if no client/Tool is able to talk to us.
		if( CheckSignal( SIGBREAKF_CTRL_C ) )
		{
			dbglog( "[master] CTRL-C received, shutting down.\n" );
			g_KeepServerRunning = 0;
			break;
		}

		//Any new client connection?  The server socket is non-blocking, so accept() returns at
		//once (EWOULDBLOCK when nobody is waiting).  No WaitSelect() here on purpose: under
		//UAE/Amiberry a bsdsocket call that is still in progress when the Amiga is reset
		//deadlocks the emulator (grey screen), and the server would sit in WaitSelect() nearly
		//all the time.  The waiting is done by Delay() above instead.
		socklen_t addrLen __attribute__((aligned(4))) = sizeof( addr );
		SOCKET newClientSocket = (SOCKET)accept(serverSocket, (struct sockaddr *)&addr, &addrLen);
		if( newClientSocket >= 0 )
		{
			//Now spawn a client thread
			dbglog( "[master] Starting client thread for new socket 0x%08x\n", newClientSocket );
			startClientThread( SocketBase, g_AEServerMessagePort, newClientSocket );
			dbglog( "[master] New client connection.\n" );
		}else
		{
			//errno is not linked to bsdsocket.library here: ask the library itself
			LONG acceptError = Errno();
			if( acceptError != EWOULDBLOCK && acceptError != EAGAIN )
				dbglog( "accept error %ld\n", (long)acceptError );
		}


		//The AppIcon: double-clicks (its image and label are kept current by a
		//process of its own, see AEStatusIcon.c)
		statusIconHandleMessages();

		if( hintWaiting && nowTicks() - hintStart >= 300 )
		{
			hintWaiting = FALSE;
			if( !statusClientFound() ) statusShowHint();
		}

		//Anything on the message port waiting?
		//dbglog( "Checking message port.\n" );
		struct Message *newMessage = GetMsg( g_AEServerMessagePort );
		if( newMessage != NULL )
		{
			//If this is a terminate message, start shutting down the clients
			struct AEMessage *aeMsg = (struct AEMessage *)newMessage;
			if( aeMsg->messageType == AEM_Shutdown )
			{
				dbglog( "[master] Got a shutdown message.\n" );

				//remove the icon immediately
				statusIconCleanup();

				//Signal every cooperating task (discovery thread + all client threads)
				//to stop.  They each observe g_KeepServerRunning and unwind on their own.
				//The orderly, time-bounded teardown happens at the 'shutdown:' label below.
				g_KeepServerRunning = 0;

				//Acknowledge the caller (e.g. ApolloExplorerTool) IMMEDIATELY so it never
				//blocks waiting on us, then fall through to the bounded teardown.
				dbglog( "[master] Acknowledging the caller's shutdown request.\n" );
				newMessage->mn_Node.ln_Type = NT_REPLYMSG;
				ReplyMsg( newMessage );

				dbglog( "[master] Starting shutdown.\n" );
				goto shutdown;
			}else if( aeMsg->messageType == AEM_ClientList )
			{
				dbglog( "[master] Got a request for the client list.\n" );

				//Get the client list
				dbglog( "[master] Lock the client list.\n" );
				lockClientThreadList();
				dbglog( "[master] Count the clients.\n" );
				UBYTE clientCount = getClientListSize();
				dbglog( "[master] Client count: %d.\n", clientCount );

				//Allocate the bytes needed to store this.
				dbglog( "[master] Form the reply message.\n" );
				LONG messageSize = sizeof( struct AEClientList ) * clientCount + sizeof( struct AEClientList ); 	//Bigger than necessary but keeps the maths simple.
				struct AEClientList *clientListMessage = (struct AEClientList *)AllocVec( messageSize, MEMF_FAST|MEMF_CLEAR );
				clientListMessage->msg.mn_Length = messageSize;
				clientListMessage->msg.mn_Node.ln_Type = NT_MESSAGE;
				clientListMessage->msg.mn_Node.ln_Pri = 0;
				clientListMessage->msg.mn_ReplyPort = g_AEServerMessagePort;
				clientListMessage->messageType = AEM_ClientList;
				clientListMessage->clientCount = clientCount;

				//Get a pointer to the start of the list in the message
				dbglog( "[master] Inserting entries into the list.\n" );
				struct ClientEntry_t
				{
					char ipAddress[ 21 ];
					short port;
				} *clientEntry = (struct ClientEntry_t*)&clientListMessage->ipAddress;

				//Populate the list
				ClientThread_t *clientListCopy = getClientThreadList();
				ClientThread_t *node = clientListCopy->next;
				int index = 0;
				while( node->next )
				{
					snprintf( clientEntry[ index ].ipAddress, sizeof( clientEntry[ index ].ipAddress ), "%u.%u.%u.%u",
					(UBYTE)node->ip[ 0 ],
					(UBYTE)node->ip[ 1 ],
					(UBYTE)node->ip[ 2 ],
					(UBYTE)node->ip[ 3 ] );
					clientEntry[ index ].port = node->port;
					dbglog( "[master] Added entry %s:%u.\n", clientEntry[ index ].ipAddress, clientEntry[ index ].port );
					index++;
					node = node->next;
				}
				dbglog( "[master] Unlocking the list.\n" );
				unlockClientThreadList();

				//Free the temporary copy returned by getClientThreadList().
				freeClientThreadList( clientListCopy );

				PutMsg( newMessage->mn_ReplyPort, (struct Message*)clientListMessage );
			}else if( aeMsg->messageType == AEM_ShowStatus )
			{
				dbglog( "[master] A second start: showing the status.\n" );
				statusShow();
				aeMsg->port = 1;
				newMessage->mn_Node.ln_Type = NT_REPLYMSG;
				ReplyMsg( newMessage );
			}else if( newMessage->mn_Node.ln_Type == NT_MESSAGE && newMessage->mn_ReplyPort != NULL
				   && ( aeMsg->messageType == AEM_NewClient || aeMsg->messageType == AEM_KillClient ) )
			{
				//A client thread that was too late to register: it waits for this answer
				dbglog( "[master] A late client thread.\n" );
				newMessage->mn_Node.ln_Type = NT_REPLYMSG;
				ReplyMsg( newMessage );
			}else{
				dbglog( "[master] We got an unknown message (0x%08x) on the message port.\n", (unsigned int)aeMsg->messageType );
			}
		}
	}

	goto shutdown;

	startfailed:
	tell( "ApolloExplorer could not start: its network port can't be used." );
	result = 1;

	shutdown:
	dbglog( "[master] Shutting down.\n" );

	//Make sure every cooperating task knows we are leaving.
	g_KeepServerRunning = 0;

	//Remove the app icon (once more is harmless).  A status requester that is still
	//open sees g_KeepServerRunning == 0 and closes; the drain below waits for it.
	statusIconCleanup();

	//Stop the discovery thread.  Bounded handshake on a PRIVATE reply port so
	//that nothing other than the ack can ever satisfy the wait, and a timeout
	//so we never hang if it has already gone.
	{
		struct MsgPort *shutdownReplyPort = CreateMsgPort();
		struct AEMessage killDiscoveryMessage;
		BOOL sent = FALSE;
		if( shutdownReplyPort != NULL )
		{
			dbglog( "[master] Signalling the discovery thread to terminate.\n" );
			memset( &killDiscoveryMessage, 0, sizeof( killDiscoveryMessage ) );
			killDiscoveryMessage.messageType = AEM_Shutdown;
			killDiscoveryMessage.msg.mn_Length = sizeof( killDiscoveryMessage );
			killDiscoveryMessage.msg.mn_ReplyPort = shutdownReplyPort;
			killDiscoveryMessage.msg.mn_Node.ln_Type = NT_MESSAGE;
			//Find and send in one go: the thread may be removing its port
			Forbid();
			struct MsgPort *discoveryMsgPort = FindPort( DISCOVERY_MESSAGE_PORT_NAME );
			if( discoveryMsgPort != NULL )
			{
				PutMsg( discoveryMsgPort, (struct Message*)&killDiscoveryMessage );
				sent = TRUE;
			}
			Permit();
		}
		if( sent )
		{
			if( !waitForAck( shutdownReplyPort, (struct Message*)&killDiscoveryMessage, 150 ) )
			{
				dbglog( "[master] Discovery did not ack within 3s; continuing.\n" );
			}
			else
			{
				dbglog( "[master] Discovery acknowledged.\n" );
			}
		}
		if( shutdownReplyPort != NULL ) DeleteMsgPort( shutdownReplyPort );
	}

	//Wait for EVERY spawned child process (client threads AND the discovery thread)
	//to exit, however long it takes: when we return from main() our code is unloaded,
	//and a child that still runs in it brings the machine down.  This used to give up
	//after 10 s, while a child can be in a send() for 30 s, or in a command that a
	//remote shell started.
	while( g_ActiveThreadCount > 0 )
	{
		answerWaitingMessages();
		Delay( 2 );
	}
	dbglog( "[master] All child threads have ended.\n" );

	//Give the children's final return-into-system a moment to complete before the
	//seglist can be unloaded.
	Delay( 5 );

	//Free the client list sentinels (all client entries are gone by now).
	destroyClientThreadList();

	//Clear out and then free the message port
	dbglog( "[master] Removing message port.\n" );
	if( g_AEServerMessagePort != NULL )
	{
		Forbid();
		RemPort( g_AEServerMessagePort );
		Permit();
		answerWaitingMessages();
		DeleteMsgPort( g_AEServerMessagePort );
		g_AEServerMessagePort = NULL;
	}

	//Shutdown the socket.
	dbglog( "[master] Closing socket.\n" );
	if( SocketBase != NULL && serverSocket >= 0 ) CloseSocket( serverSocket );

	//Close bsdsocket.library from the task that opened it.  Leaving it open can
	//stall this task's exit on some TCP stacks.
	if( SocketBase != NULL )
	{
		CloseLibrary( SocketBase );
		SocketBase = NULL;
	}

	dbglog( "[master] Terminating.\n" );
	return result;
}




