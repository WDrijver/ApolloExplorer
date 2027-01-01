/*
 * AEHintWindow.c
 *
 * The window after a start from the icon when no client is found.  Laid out
 * after the MUI style guide of ApolloOS R10: a header with the name, a framed
 * group, a framed row with the button.  The look itself comes from the user's
 * MUI settings: nothing of it is set here.
 */

#include <exec/types.h>
#include <dos/dos.h>
#include <intuition/intuition.h>
#include <libraries/mui.h>

#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <clib/alib_protos.h>

#include "protocolTypes.h"
#include "AEStatusIcon.h"
#include "AEHintWindow.h"

struct Library *MUIMasterBase = NULL;	//Only the hint's process uses it

#define ID_OK 1

static Object *textLine( const char *text )
{
	return TextObject,
		MUIA_Text_Contents, (ULONG)text,
	End;
}

BOOL hintWindowMUI( BOOL (*keepOpen)( void ) )
{
	BOOL shown = FALSE;
	Object *app, *window, *ok;

	//Version 19 is MUI 3.8
	if( ( MUIMasterBase = OpenLibrary( (CONST_STRPTR)MUIMASTER_NAME, 19 ) ) == NULL ) return FALSE;

	app = ApplicationObject,
		MUIA_Application_Title,			(ULONG)"ApolloExplorer",
		MUIA_Application_Version,		(ULONG)"$VER: ApolloExplorer " VERSION_STRING " (01.01.2027)",
		MUIA_Application_Description,	(ULONG)"File transfer between an Apollo and a computer",
		MUIA_Application_Base,			(ULONG)"APOLLOEXPLORER",
		MUIA_Application_UseRexx,		FALSE,
		MUIA_Application_UseCommodities, FALSE,		//a passing window, not a program for Exchange

		SubWindow, (ULONG)( window = WindowObject,
			MUIA_Window_Title,			(ULONG)"ApolloExplorer",
			MUIA_Window_CloseGadget,	FALSE,
			MUIA_Window_SizeGadget,		FALSE,

			WindowContents, (ULONG)( VGroup,
				MUIA_Group_HorizSpacing, 4,
				MUIA_Group_VertSpacing, 4,

				Child, (ULONG)( HGroup,
					MUIA_Background, MUII_SHINE,
					MUIA_Frame, MUIV_Frame_Group,
					Child, (ULONG)textLine( "\33c\33b ApolloExplorer " ),
				End ),

				//The empty lines are objects of their own: not every MUI
				//keeps an empty line at the end of a text
				Child, (ULONG)( VGroup,
					MUIA_Frame, MUIV_Frame_Group,
					MUIA_Group_HorizSpacing, 4,
					MUIA_Group_VertSpacing, 4,
					Child, (ULONG)textLine( " " ),
					Child, (ULONG)textLine( "\33c" HINT_RUNNING ),
					Child, (ULONG)textLine( " " ),
					Child, (ULONG)textLine( "\33c" HINT_OPEN ),
					Child, (ULONG)textLine( " " ),
					Child, (ULONG)textLine( "\33c" HINT_DOWNLOAD ),
					Child, (ULONG)textLine( " " ),
				End ),

				Child, (ULONG)( HGroup,
					MUIA_Frame, MUIV_Frame_Group,
					MUIA_Group_HorizSpacing, 4,
					MUIA_Group_VertSpacing, 4,
					Child, (ULONG)( RectangleObject, End ),
					Child, (ULONG)( ok = SimpleButton( "_OK" ) ),
					Child, (ULONG)( RectangleObject, End ),
				End ),
			End ),
		End ),
	End;

	if( app != NULL )
	{
		ULONG open = 0, signals = 0;

		DoMethod( ok, MUIM_Notify, MUIA_Pressed, FALSE,
				  (ULONG)app, 2, MUIM_Application_ReturnID, ID_OK );
		DoMethod( ok, MUIM_Set, MUIA_CycleChain, TRUE );
		SetAttrs( window, MUIA_Window_ActiveObject, (ULONG)ok, TAG_DONE );
		SetAttrs( window, MUIA_Window_Open, TRUE, TAG_DONE );
		GetAttr( MUIA_Window_Open, window, &open );
		shown = open != 0;

		//Polls, because the window also closes when a client appears
		while( shown && keepOpen() )
		{
			ULONG id = DoMethod( app, MUIM_Application_NewInput, (ULONG)&signals );
			if( id == ID_OK || id == (ULONG)MUIV_Application_ReturnID_Quit ) break;
			if( signals )
			{
				Delay( 2 );
				//Only what arrived, and cleared, as Wait() would do it
				signals &= SetSignal( 0, signals );
			}
		}
		MUI_DisposeObject( app );
	}

	CloseLibrary( MUIMasterBase );
	MUIMasterBase = NULL;
	return shown;
}
