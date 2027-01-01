/* The window that tells where to find a client (AEHintWindow.c). */

#ifndef AEHINTWINDOW_H_
#define AEHINTWINDOW_H_

#include <exec/types.h>

#define HINT_RUNNING	"ApolloExplorer is running, but no Client connection is active yet"
#define HINT_OPEN		"Open ApolloExplorer on your computer to transfer files."
#define HINT_DOWNLOAD	"Download for Linux, macOS and Windows: apolloupdate.com"

/* Until OK, or until keepOpen() is FALSE.  FALSE: no MUI, nothing was shown. */
BOOL hintWindowMUI( BOOL (*keepOpen)( void ) );

#endif /* AEHINTWINDOW_H_ */
