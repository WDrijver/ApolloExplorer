/*
 * DirectoryList.c
 *
 *  Created on: May 21, 2021
 *      Author: rony
 */

#include "DirectoryList.h"


#define DBGOUT 0

#ifdef __GNUC__
#if DBGOUT
#include <stdio.h>
#endif
#include <string.h>
#include <proto/dos.h>
#include <proto/exec.h>
#endif

#ifdef __VBCC__

#endif


#include "AEUtil.h"

#define LISTING_START_SIZE 0x8000

//Lists the directory with Lock/Examine/ExNext.  It used MatchFirst() before, which takes
//the path as a pattern: a drawer with one of # ? ( ) [ ] | ~ % in its name was not found,
//or another one was listed.
ProtocolMessageDirectoryList_t *getDirectoryList( char *path )
{
	struct FileInfoBlock *fib = NULL;
	ProtocolMessageDirectoryList_t *dirListMsg = NULL;
	ProtocolMessage_DirEntry_t *entry = NULL;
	char lockPath[ MAX_FILEPATH_LENGTH ] __attribute__((aligned(4)));
	ULONG bufferSize = LISTING_START_SIZE;
	ULONG used = 0;
	ULONG nameLength = 0;
	ULONG entrySize = 0;
	ULONG pathLength = strlen( path );
	BPTR lock = 0;
	BOOL complete = FALSE;

	dbglog( "[getDirectoryList] Getting directory list for path %s.\n", path );
	if( pathLength == 0 || pathLength >= sizeof( lockPath ) )
		return NULL;

	//"Drawer/" means "Drawer" here, but "Drawer//" and ":/" go one level up
	strcpy( lockPath, path );
	if( pathLength > 1 && lockPath[ pathLength - 1 ] == '/' && lockPath[ pathLength - 2 ] != '/' && lockPath[ pathLength - 2 ] != ':' )
		lockPath[ pathLength - 1 ] = 0;

	lock = Lock( (STRPTR)lockPath, ACCESS_READ );
	fib = AllocDosObject( DOS_FIB, NULL );

	//Every call gets its own message (the caller FreeVec's it after sending): client
	//threads list directories concurrently, so a shared static buffer was overwritten
	//mid-send and freed twice on the error path.
	dirListMsg = ( ProtocolMessageDirectoryList_t* )AllocVec( bufferSize, MEMF_FAST|MEMF_CLEAR );
	if( lock && fib && dirListMsg && Examine( lock, fib ) )
	{
		//The first entry is the directory itself, with the path as it was requested
		entry = &dirListMsg->entries[ 0 ];
		entry->entrySize = sizeof( ProtocolMessage_DirEntry_t ) + pathLength;
		entry->size = 0;
		entry->type = DET_USERDIR;
		CopyMem( path, entry->filename, pathLength );
		dirListMsg->entryCount = 1;
		used = (ULONG)entry + entry->entrySize - (ULONG)dirListMsg;

		//A file has no entries
		complete = fib->fib_DirEntryType < 0;
		while( !complete )
		{
			if( !ExNext( lock, fib ) )
			{
				complete = IoErr() == ERROR_NO_MORE_ENTRIES;
				break;
			}

			//Note: because of the char[1] member of the ProtocolMessage_DirEntry_t we don't need an extra byte for the '\0'
			nameLength = strlen( (char*)fib->fib_FileName );
			entrySize = sizeof( ProtocolMessage_DirEntry_t ) + nameLength;
			if( used + entrySize > bufferSize )
			{
				//Double the room
				ProtocolMessageDirectoryList_t *biggerMsg = ( ProtocolMessageDirectoryList_t* )AllocVec( bufferSize * 2, MEMF_FAST|MEMF_CLEAR );
				if( biggerMsg == NULL )
				{
					dbglog( "[getDirectoryList] Unable to allocate %lu bytes for the listing of '%s'.\n", bufferSize * 2, path );
					break;
				}
				CopyMem( dirListMsg, biggerMsg, used );
				FreeVec( dirListMsg );
				dirListMsg = biggerMsg;
				bufferSize *= 2;
			}

			//Add this entry.  The memory is clear, so the name is terminated.
			entry = (ProtocolMessage_DirEntry_t*)( (char*)dirListMsg + used );
			entry->entrySize = entrySize;
			entry->size = fib->fib_Size;
			entry->type = fib->fib_EntryType;
			CopyMem( fib->fib_FileName, entry->filename, nameLength );
			dirListMsg->entryCount++;
			used += entrySize;
		}
	}
	if( fib ) FreeDosObject( DOS_FIB, fib );
	if( lock ) UnLock( lock );

	//An incomplete listing would look like a complete one, so return none at all
	if( !complete )
	{
		dbglog( "[getDirectoryList] Can't list '%s'.\n", path );
		if( dirListMsg ) FreeVec( dirListMsg );
		return NULL;
	}

	dirListMsg->header.token = MAGIC_TOKEN;
	dirListMsg->header.type = PMT_DIR_LIST;
	dirListMsg->header.length = used;
	dbglog( "[getDirectoryList] There are %u entries in '%s', %lu bytes.\n", dirListMsg->entryCount, path, used );
	return dirListMsg;
}
