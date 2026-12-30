#include "DeletePath.h"

#include <string.h>
#include <dos/dos.h>
#include <clib/dos_protos.h>
#include <clib/exec_protos.h>

#define DBGOUT 0
#include "AEUtil.h"
#include "protocolTypes.h"
#define BNULL 0


#define DELETE_MSG_SIZE ( sizeof( ProtocolMessage_PathDeleted_t ) + (MAX_FILEPATH_LENGTH*3) )   //We allocate enough space for unexpectedly long paths
#define DELETE_ANCHOR_SIZE ( sizeof( struct AnchorPath ) + (MAX_FILEPATH_LENGTH*3) )

DeleteContext_t *allocateDeleteContext()
{
    DeleteContext_t *context = AllocVec( sizeof( DeleteContext_t ), MEMF_FAST|MEMF_CLEAR );
    if( context == NULL ) return NULL;

    context->pathDelMsg = AllocVec( DELETE_MSG_SIZE, MEMF_FAST|MEMF_CLEAR );
    context->anchorPath = AllocVec( DELETE_ANCHOR_SIZE, MEMF_FAST|MEMF_CLEAR );
    if( context->pathDelMsg == NULL || context->anchorPath == NULL )
    {
        if( context->pathDelMsg != NULL ) FreeVec( context->pathDelMsg );
        if( context->anchorPath != NULL ) FreeVec( context->anchorPath );
        FreeVec( context );
        return NULL;
    }

    //Set up the message
    context->pathDelMsg->header.type = PMT_PATH_DELETED;
    context->pathDelMsg->header.length = sizeof( *context->pathDelMsg );  //This needs to be overwritten on a per-path basis
    context->pathDelMsg->header.token = MAGIC_TOKEN;
    return context;
}

void freeDeleteContext( DeleteContext_t *context )
{
    if( context == NULL ) return;
    endRecursiveDelete( context );
    FreeVec( context->pathDelMsg );
    FreeVec( context->anchorPath );
    FreeVec( context );
}

static void initialiseDelete( DeleteContext_t *context )
{
    //Just to be on the safe side, clear out the memory structs
    memset( context->pathDelMsg, 0, DELETE_MSG_SIZE );
    memset( context->anchorPath, 0, DELETE_ANCHOR_SIZE );
    memset( context->currentPath, 0, sizeof( context->currentPath ) );
    context->anchorPath->ap_Strlen = MAX_FILEPATH_LENGTH;
}

BOOL inline isDeletable( struct	FileInfoBlock *fib )
{
	if( fib->fib_Protection & FIBF_DELETE )
		return FALSE;
	return TRUE;
}


//DeleteFile(), reliable on ApolloOS: its dos.library returns a BOOL there, so only the
//lower 16 bits count.  The upper ones are garbage, and a failure looked like a success.
static BOOL deleteFileChecked( char *path )
{
	return (WORD)DeleteFile( (STRPTR)path ) != 0;
}

ProtocolMessage_PathDeleted_t *deleteFile( char *path, DeleteContext_t *context )
{
	dbglog( "[deleteFile] Deleting file '%s'\n", path );
    //First check that the string is valid
    if( path == NULL || ( strlen( path ) > MAX_FILEPATH_LENGTH ) )
    {
        //Well we are already carrying out an operation
        context->pathDelMsg->deleteSucceeded = 0;
        context->pathDelMsg->failureReason = DFR_PATH_NOT_FOUND;
        context->pathDelMsg->deleteCompleted = 0;
        context->pathDelMsg->filePath[ 0 ] = 0;
        context->pathDelMsg->header.length = sizeof( *context->pathDelMsg );
        context->pathDelMsg->header.type = PMT_PATH_DELETED;
        context->pathDelMsg->header.token = MAGIC_TOKEN;
        return context->pathDelMsg;
    }

    //First, check that we aren't in a current operation
    if( strlen( context->currentPath ) )
    {
        //Well we are already carrying out an operation
        context->pathDelMsg->deleteSucceeded = 0;
        context->pathDelMsg->failureReason = DFR_OPERATION_ALREADY_UNDERWAY;
        context->pathDelMsg->deleteCompleted = 0;
        context->pathDelMsg->header.type = PMT_PATH_DELETED;
        context->pathDelMsg->header.token = MAGIC_TOKEN;
        context->pathDelMsg->filePath[ 0 ] = 0;
        context->pathDelMsg->header.length = sizeof( *context->pathDelMsg );
        return context->pathDelMsg;
    }

    //Initialise the delete (if we didn't already)
    initialiseDelete( context );

    //Do the delete
	if( deleteFileChecked( path ) )
	{
		dbglog( "[deleteFile] Deleted file '%s'\n", path );
		context->pathDelMsg->deleteSucceeded = 1;
		context->pathDelMsg->failureReason = DFR_NONE;
		context->pathDelMsg->deleteCompleted = 1;
		context->pathDelMsg->header.type = PMT_PATH_DELETED;
		context->pathDelMsg->header.token = MAGIC_TOKEN;
		context->pathDelMsg->header.length = sizeof( *context->pathDelMsg );
		context->pathDelMsg->filePath[ 0 ] = 0;
		return context->pathDelMsg;
	}

    //Else we had some sort of missmatch
    context->failureReason = DFR_UNKNOWN;
    return getDeleteError( context );
}

//Delete one file, link or empty drawer, also when it is protected against that
static BOOL deleteOne( char *path, struct FileInfoBlock *fib )
{
	if( fib != NULL && !isDeletable( fib ) )
		SetProtection( (STRPTR)path, 0 );
	if( deleteFileChecked( path ) )
		return TRUE;
	if( IoErr() != ERROR_DELETE_PROTECTED )
		return FALSE;
	SetProtection( (STRPTR)path, 0 );
	return deleteFileChecked( path );
}

//End the match and leave the drawer
static void leaveDirectory( DeleteContext_t *context )
{
	//Only end a match that was started and not yet ended
	if( context->matchActive )
	{
		MatchEnd( context->anchorPath );
		context->matchActive = FALSE;
	}
	if( context->rootLock != BNULL )
	{
		CurrentDir( context->oldCurrentDir );
		UnLock( context->rootLock );
		context->rootLock = BNULL;
	}
	context->firstMatch = FALSE;
}

char startRecursiveDelete( char* path, DeleteContext_t *context )
{
    //First check that the string is valid
    if( path == NULL || strlen( path ) > MAX_FILEPATH_LENGTH )
    {
        //Well we are already carrying out an operation
        context->failureReason = DFR_PATH_NOT_FOUND;
        memset( context->currentPath, 0, sizeof( context->currentPath ) );
        dbglog( "[startRecursiveDelete] Path invalid or missing.\n" );
        return 1;
    }

    //First, check that we aren't in a current operation
    if( strlen( context->currentPath ) )
    {
        //Well we are already carrying out an operation
        context->failureReason = DFR_OPERATION_ALREADY_UNDERWAY;
        dbglog( "[startRecursiveDelete] Delete is already underway.\n" );
        return 1;
    }

    //Initialise the deletion
    initialiseDelete( context );
    strncpy( context->currentPath, path, sizeof( context->currentPath ) - 1 );
    context->failureReason = DFR_NONE;

    strncpy( context->rootPath, path, sizeof( context->rootPath ) - 1 );

    dbglog( "[startRecursiveDelete] Starting recursive delete for path %s\n", context->currentPath );

    //An empty drawer or a link goes right away.  A link must never be followed: that
    //would delete what it points to.
    context->rootPending = TRUE;
    if( deleteOne( context->rootPath, NULL ) )
    	return 0;	//getNextFileDeleted() reports it
    if( IoErr() != ERROR_DIRECTORY_NOT_EMPTY )
    {
    	dbglog( "[startRecursiveDelete] Can't delete %s.\n", context->rootPath );
    	context->failureReason = DFR_UNKNOWN;
    	context->rootPending = FALSE;
    	return 1;
    }

    //Match everything in the drawer, from inside it.  Its path must not be part of the
    //pattern: with "x#?" as the name of the drawer, "xyz" next to it was deleted too.
    context->rootLock = Lock( (STRPTR)context->rootPath, ACCESS_READ );
    if( context->rootLock == BNULL )
    {
    	context->failureReason = DFR_PATH_NOT_FOUND;
    	context->rootPending = FALSE;
    	return 1;
    }
    context->oldCurrentDir = CurrentDir( context->rootLock );
    context->matchActive = TRUE;
    context->firstMatch = MatchFirst( (STRPTR)"#?", context->anchorPath ) == 0;

    return 0;
}

ProtocolMessage_PathDeleted_t *getDeleteError( DeleteContext_t *context )
{
    //Form the message based on the last operations
    context->pathDelMsg->deleteSucceeded = context->failureReason > DFR_NONE ? 0 : 1;
    context->pathDelMsg->deleteCompleted = 0;
    context->pathDelMsg->failureReason = context->failureReason;
    context->pathDelMsg->header.type = PMT_PATH_DELETED;
    context->pathDelMsg->header.token = MAGIC_TOKEN;
    context->pathDelMsg->header.length = sizeof( *context->pathDelMsg );
    context->pathDelMsg->filePath[ 0 ] = 0;
    //context->pathDelMsg->header.length = sizeof( *context->pathDelMsg ) + strlen( context->currentPath );
    return context->pathDelMsg;
}

ProtocolMessage_PathDeleted_t *getNextFileDeleted( DeleteContext_t *context )
{
	struct AnchorPath *anchor = context->anchorPath;
	BOOL deleted = FALSE;
	ULONG length;

	//Nothing to report about a drawer that is entered, so go on until something is deleted
	for( ;; )
	{
		if( !context->matchActive || ( !context->firstMatch && MatchNext( anchor ) != 0 ) )
		{
			//Everything in the drawer has had its turn.  Leave it and delete it, unless
			//startRecursiveDelete() did that already.
			BOOL wasActive = context->matchActive;
			leaveDirectory( context );
			if( !context->rootPending )
			{
				memset( context->currentPath, 0, sizeof( context->currentPath ) );
				return NULL;
			}
			context->rootPending = FALSE;
			deleted = wasActive ? deleteOne( context->rootPath, NULL ) : TRUE;
			strncpy( context->currentPath, context->rootPath, sizeof( context->currentPath ) - 1 );
			break;
		}
		context->firstMatch = FALSE;

		//Going into a drawer.  It comes back with APF_DIDDIR when all in it is done.
		//Links to drawers have another type and are not followed.
		if( anchor->ap_Info.fib_EntryType == DET_USERDIR && !( anchor->ap_Flags & APF_DIDDIR ) )
		{
			anchor->ap_Flags |= APF_DODIR;
			continue;
		}
		anchor->ap_Flags &= ~APF_DIDDIR;
		deleted = deleteOne( (char*)anchor->ap_Buf, &anchor->ap_Info );

		//The full path, for the client
		memset( context->currentPath, 0, sizeof( context->currentPath ) );
		strncpy( context->currentPath, context->rootPath, MAX_FILEPATH_LENGTH );
		length = strlen( context->currentPath );
		if( length && context->currentPath[ length - 1 ] != ':' && context->currentPath[ length - 1 ] != '/' )
			context->currentPath[ length++ ] = '/';
		strncpy( context->currentPath + length, (char*)anchor->ap_Buf, sizeof( context->currentPath ) - length - 1 );
		break;
	}
	dbglog( "[getNextFileDeleted] %s: %s\n", context->currentPath, deleted ? "deleted" : "failed" );

	//Form the response message
	context->pathDelMsg->deleteSucceeded = deleted ? 1 : 0;
	context->pathDelMsg->failureReason = deleted ? DFR_NONE : DFR_UNKNOWN;
	context->pathDelMsg->deleteCompleted = 0;
	context->pathDelMsg->header.type = PMT_PATH_DELETED;
	context->pathDelMsg->header.token = MAGIC_TOKEN;
	memset( context->pathDelMsg->filePath, 0, MAX_FILEPATH_LENGTH + 1 );
	strncpy( context->pathDelMsg->filePath, context->currentPath, MAX_FILEPATH_LENGTH );
	context->pathDelMsg->header.length = sizeof( *context->pathDelMsg ) + strlen( context->pathDelMsg->filePath );
	return context->pathDelMsg;
}

char endRecursiveDelete( DeleteContext_t *context )
{
	leaveDirectory( context );
	context->rootPending = FALSE;
	memset( context->currentPath, 0, sizeof( context->currentPath ) );
	return 0;
}


ProtocolMessage_PathDeleted_t *getRecusiveDeleteCompletedMessage( DeleteContext_t *context )
{
	context->pathDelMsg->deleteSucceeded = 1;
	context->pathDelMsg->deleteCompleted = 1;
	context->pathDelMsg->failureReason = DFR_NONE;
	context->pathDelMsg->filePath[0] = '\0';
    context->pathDelMsg->header.type = PMT_PATH_DELETED;
    context->pathDelMsg->header.token = MAGIC_TOKEN;
	context->pathDelMsg->header.length = sizeof( *context->pathDelMsg );
	return context->pathDelMsg;
}
