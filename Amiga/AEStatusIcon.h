/*
 * AEStatusIcon.h
 *
 * The server's Workbench AppIcon as a live status display: an image per
 * state (idle, client connected, receiving, sending, both, error) and a
 * label with the transfer rate.  A double-click opens a small status
 * requester that can also stop the server.
 */

#ifndef AESTATUSICON_H_
#define AESTATUSICON_H_

#include <exec/types.h>

typedef enum
{
	AES_Idle = 0,
	AES_Connected,
	AES_Receiving,
	AES_Sending,
	AES_Both,
	AES_Error,
	AES_Count
} AEStatusState_t;

/* Master task only. */
void statusIconInit( void );
void statusIconHandleMessages( void );	/* AppIcon double-clicks */
void statusIconCleanup( void );

/* The status requester; comes to the front when it is open already. */
void statusShow( void );

/* Started from an icon and no client found: tell where the client is.  Closes
 * by itself when one is found. */
BOOL statusClientFound( void );
void statusShowHint( void );

/* A requester in the caller's own task: EasyRequest()'s answer. */
LONG statusAsk( const char *text, const char *buttons );

/* The master calls this in its loop: it got time to run. */
void statusMasterRuns( void );

/* The system time in ticks (1/50 s). */
ULONG nowTicks( void );

/* Any task: counters for the display. */
void statusAddBytesIn( ULONG bytes );
void statusAddBytesOut( ULONG bytes );
void statusNoteError( void );

#endif /* AESTATUSICON_H_ */
