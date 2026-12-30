// The upload and download dialogs of the app, without a window on the screen.
//   guitest <host> <seconds> up <remote drawer> <local path>...
//   guitest <host> <seconds> cancelup <remote drawer> <first file> <second file>
//   guitest <host> <seconds> down <local dir> <remote file>...
// Message boxes are printed and closed.  Exit code: 0 the dialog said "all done"
// without a message box, 1 it showed one, 3 it never ended.
#include "dialoguploadfile.h"
#include "dialogdownloadfile.h"
#include <QApplication>
#include <QEventLoop>
#include <QFileInfo>
#include <QMessageBox>
#include <QRegularExpression>
#include <QTimer>
#include <cstdio>
#include <unistd.h>

static void pump( int ms )
{
    QEventLoop loop;
    QTimer::singleShot( ms, &loop, &QEventLoop::quit );
    loop.exec();
}

int main( int argc, char **argv )
{
    QApplication app( argc, argv );
    if( argc < 6 ) return 2;
    app.setQuitOnLastWindowClosed( false );
    qRegisterMetaType<QHostAddress>();
    qRegisterMetaType<QSharedPointer<DirectoryListing>>();
    const QHostAddress host( argv[ 1 ] );
    const int limit = atoi( argv[ 2 ] ) * 1000;
    const QString mode = argv[ 3 ], target = argv[ 4 ];
    QStringList paths;
    for( int i = 5; i < argc; i++ ) paths.append( QString::fromLocal8Bit( argv[ i ] ) );

    int boxes = 0;
    bool done = false;
    QEventLoop loop;
    QTimer::singleShot( limit, &loop, &QEventLoop::quit );
    QTimer watch;
    QObject::connect( &watch, &QTimer::timeout, &app, [&]() {
        QMessageBox *box = qobject_cast<QMessageBox*>( QApplication::activeModalWidget() );
        if( !box ) return;
        boxes++;
        printf( "box: %s\n", qPrintable( box->text().simplified() ) );
        box->done( QMessageBox::Ok );
        QTimer::singleShot( 1500, &loop, &QEventLoop::quit );
    } );
    watch.start( 50 );

    if( mode == "down" )
    {
        DialogDownloadFile dialog;
        pump( 300 );
        dialog.connectToHost( host, 30302 );
        pump( 700 );
        QObject::connect( &dialog, &DialogDownloadFile::allFilesDownloaded, &loop, [&]() { done = true; loop.quit(); } );
        QList<QPair<QString,QString>> files;
        for( const QString &path : paths )
            files.append( { target + "/" + path.section( QRegularExpression( "[:/]" ), -1 ), path } );
        dialog.startDownload( files );
        if( !done ) loop.exec();
    }
    else
    {
        DialogUploadFile dialog;
        pump( 300 );
        dialog.connectToHost( host, 30302 );
        pump( 700 );
        QSharedPointer<DirectoryListing> drawer( new DirectoryListing );
        drawer->setName( target );
        drawer->setPath( target );
        if( mode == "cancelup" )
        {
            dialog.startUpload( drawer, { paths.takeFirst() } );
            pump( 400 );
            QMetaObject::invokeMethod( &dialog, "onCancelButtonReleasedSlot" );
            pump( 200 );
        }
        QObject::connect( &dialog, &DialogUploadFile::allFilesUploadedSignal, &loop, [&]() { done = true; loop.quit(); } );
        dialog.startUpload( drawer, paths );
        if( !done ) loop.exec();
    }
    printf( "%s, %d message boxes\n", done ? "all done" : "not done", boxes );
    fflush( stdout );
    _exit( boxes ? 1 : done ? 0 : 3 );
}
