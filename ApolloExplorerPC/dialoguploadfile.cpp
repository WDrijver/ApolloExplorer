#include "dialoguploadfile.h"
#include "ui_dialoguploadfile.h"

#include <QMessageBox>
#include <QThread>
#include <QtEndian>
#include <QFileInfo>
#include <QDir>
#include <QFile>

#define DEBUG 1
#include "AEUtils.h"


DialogUploadFile::DialogUploadFile(QWidget *parent) :
    QDialog(parent),
    ui(new Ui::DialogUploadFile),
    m_UploadThread( this ),
    m_UploadList( ),
    m_UploadRetryList( ),
    m_CurrentLocalFilePath( "" ),
    m_CurrentRemoteFilePath( "" ),
    m_LostConnections( 0 ),
    m_Connected( false )
{
    ui->setupUi(this);

    //Signals and Slots
    connect( this, &DialogUploadFile::startupUploadSignal, &m_UploadThread, &UploadThread::onStartFileSlot );
    connect( &m_UploadThread, &UploadThread::abortedSignal, this, &DialogUploadFile::onAbortedSlot );
    connect( &m_UploadThread, &UploadThread::connectedToServerSignal, this, &DialogUploadFile::onConnectedToHostSlot );
    connect( &m_UploadThread, &UploadThread::uploadCompletedSignal, this, &DialogUploadFile::onStartNextFileUploadSlot );
    connect( &m_UploadThread, &UploadThread::uploadProgressSignal, this, &DialogUploadFile::onProgressUpdate );
    connect( &m_UploadThread, &UploadThread::outgoingBytesSignal, this, &DialogUploadFile::outgoingBytesSignal );
    connect( &m_UploadThread, &UploadThread::uploadFailedSignal, this, &DialogUploadFile::onUploadFailedSlot );
    connect( &m_UploadThread, &UploadThread::directoryCreationCompletedSignal, this, &DialogUploadFile::onStartNextDirectoryCreationSlot );
    connect( &m_UploadThread, &UploadThread::directoryCreationFailedSignal, this, &DialogUploadFile::onDirectoryCreateFailedSlot );
    connect( &m_UploadThread, &UploadThread::operationTimedOutSignal, this, &DialogUploadFile::onOperationTimedOutSlot );
    connect( &m_UploadThread, &UploadThread::disconnectedFromServerSignal, this, &DialogUploadFile::onDisconnectedFromHostSlot );
    connect( this, &DialogUploadFile::createDirectorySignal, &m_UploadThread, &UploadThread::onCreateDirectorySlot );

    //Gui signal slots
    connect( ui->buttonBoxCancel, &QDialogButtonBox::rejected, this, &DialogUploadFile::onCancelButtonReleasedSlot );


    //Give up when the server doesn't come back
    m_ReconnectTimer.setSingleShot( true );
    m_ReconnectTimer.setInterval( 15000 );
    connect( &m_ReconnectTimer, &QTimer::timeout, this, [this]() { if( !m_Connected ) giveUp( "The connection was lost and the server doesn't answer" ); } );

    //Set the window title
    this->setWindowTitle( "Upload" );

    //Start the upload thread
    m_UploadThread.start();
}

DialogUploadFile::~DialogUploadFile()
{
    m_UploadThread.stopThread();
    m_UploadThread.wait();
    delete ui;
}

void DialogUploadFile::connectToHost(QHostAddress host, quint16 port)
{
    //qDebug() << "Connecting to server.";
    m_Host=host;
    m_Port=port;
    m_UploadThread.onConnectToHostSlot( host, port );
}

void DialogUploadFile::disconnectFromhost()
{
    //qDebug() << "Disconnecting to server.";
    cleanup();      //First, so that the disconnect doesn't look like a lost connection
    m_UploadThread.onDisconnectFromHostRequestedSlot();
    resetDialog();
}

void DialogUploadFile::startUpload( QSharedPointer<DirectoryListing> remotePath, QStringList localPaths)
{
    if( m_UploadList.size() > 0 || !m_CurrentRemoteFilePath.isEmpty() )
        return; //Sorry, but we are already uploading

    //Set the window title and retry count
    m_RetryCount = RETRY_COUNT;
    m_LostConnections = 0;
    this->setWindowTitle( "Uploading...." );
    ui->progressBar->setValue( 0 );
    ui->labelFilesRemaining->setText( "Files remaing: - ");
    ui->labelSpeed->setText( "Speed: -" );
    ui->labelUpload->setText( "Initialising upload." );

    show();
    //we need to parse list of local paths and check for directories
    QStringListIterator localPathIter( localPaths );
    QList<QPair<QString,QString>> uploadList;
    bool error = false;

    //Go through the local list of files
    while( localPathIter.hasNext() )
    {
        QString localFilePath = localPathIter.next();
        QString remoteFilePath = remotePath->Path();

        //Get the file information for this path
        QFileInfo localFileInfo( localFilePath );

        //get the Filename
        QString localFilename = localFileInfo.fileName();
        if( localFileInfo.isDir() )
        {
            //Due to a bug in Qt5 on MacOS, I can't rely on QFileInfo::filename() to get the name of the directory (without the path)
            const QDir localDirectory(localFilePath);
            localFilename = localDirectory.dirName();
        }

        //We need to add the subdirectory/filename to the remote path
        if( remoteFilePath.endsWith( ":" ) )
            remoteFilePath += localFilename;
        else
            remoteFilePath += "/" + localFilename;

        //If this is a directory, we need to create it
        if( localFileInfo.isDir() )
        {
            auto subDirList = createRemoteDirectoryStructure( localFilePath, remoteFilePath, error );
            if( error )
            {
                WARNLOG << "Failed to create the directory structure " << remoteFilePath;
                return;
            }

            //Append this to the list
            uploadList.append( subDirList );
            continue;
        }

        //If this is a file, just add it to the list
        uploadList.append( QPair<QString,QString>( localFilePath, remoteFilePath ) );
    }

    //Start the next upload
    m_UploadList.append( uploadList );
    onStartNextDirectoryCreationSlot();
}

QList<QPair<QString,QString>> DialogUploadFile::createRemoteDirectoryStructure(QString localPath, QString remotePath, bool& error )
{
    QList<QPair<QString,QString>> files;
    DBGLOG << "Creating directory " << remotePath;
    ui->labelUpload->setText( "Creating directory " + remotePath );

    //Add this directory to the list of directories to create
    m_RemoteDirectories.append( remotePath );

    //Open the local path and check all the directories that will need to exist remotely
    QDir localRootDir( localPath );
    QStringList subdirectories = localRootDir.entryList();
    QStringListIterator iter( subdirectories );
    while( iter.hasNext() )
    {
        QString entryName = iter.next();

        //Form the next directory level names
        QString nextLocalPath = localPath + "/" + entryName;
        QString nextRemotePath = remotePath;
        if( nextRemotePath.endsWith( ":" ) || nextRemotePath.endsWith( "/" ) )
            nextRemotePath += entryName;
        else
            nextRemotePath += "/" + entryName;

        //If it is a file, just add it to the list
        QFileInfo fileInfo( nextLocalPath );
        if( fileInfo.isFile() )
        {
            DBGLOG << "Adding file " << nextLocalPath << " ------> " << nextRemotePath << " to upload list.";
            QPair<QString, QString> filePair( nextLocalPath, nextRemotePath );
            files.append( filePair );
            continue;
        }

        //A directory requires exploring
        if( fileInfo.isDir() )
        {
            //For unix machines, we want to skip some names
            if( entryName == "." || entryName == ".." )
                continue;

            //Create the this on the remote
            bool errorOnSubdir = false;
            auto subdirFiles = createRemoteDirectoryStructure( nextLocalPath, nextRemotePath, errorOnSubdir );
            if( errorOnSubdir )
            {
                error = true;
                return files;
            }

            //Add the files we find bellow
            files.append( subdirFiles );

            continue;
        }
    }

    //If we made it this far, we must have done everything right
    error = false;
    return files;
}

void DialogUploadFile::resetDialog()
{
    //Reset the gui elements
    ui->labelFilesRemaining->setText( "Remaining: - " );
    ui->labelSpeed->setText( "speed: - " );
    ui->labelUpload->setText( "Uploading: - " );
    ui->progressBar->setValue( 0 );
}

void DialogUploadFile::onCancelButtonReleasedSlot()
{
    //Stop the file that is on its way: it went on behind the hidden window and
    //kept the next upload from starting
    m_UploadThread.onCancelUploadSlot();
    resetDialog();
    cleanup();
    hide();
}

void DialogUploadFile::onConnectedToHostSlot()
{
    DBGLOG << "Upload thread Connected.";

    m_Connected = true;
    m_ReconnectTimer.stop();

    //Do we have tasks to continue?  Also when the file under way was the last one.
    requeueCurrent();
    if( m_RemoteDirectories.count() )
    {
        onStartNextDirectoryCreationSlot();
    }
    else if( m_UploadList.count() )
    {
        DBGLOG << "Restarting upload.";
        ui->labelUpload->setText( "Restarting upload." );
        onStartNextFileUploadSlot();
    }
}

void DialogUploadFile::onDisconnectedFromHostSlot()
{
    DBGLOG << "Upload thread disconnected.";
    m_Connected = false;

    //Nothing under way?  Then there is nothing to rescue.
    if( m_CurrentRemoteFilePath.isEmpty() )
        return;

    //Connect again and do the current file again, but not for ever
    if( ++m_LostConnections > 3 )
    {
        m_UploadThread.onConnectToHostSlot( m_Host, m_Port );
        giveUp( "The connection was lost again and again" );
        return;
    }
    ui->labelUpload->setText( "Connection lost.  Retrying....." );
    requeueCurrent();
    m_ReconnectTimer.start();
    m_UploadThread.onConnectToHostSlot( m_Host, m_Port );
}

void DialogUploadFile::requeueCurrent()
{
    //No local path means that we were creating a directory
    if( m_CurrentRemoteFilePath.isEmpty() )
        return;
    if( m_CurrentLocalFilePath.isEmpty() )
        m_RemoteDirectories.push_front( m_CurrentRemoteFilePath );
    else
        m_UploadList.push_front( QPair<QString,QString>( m_CurrentLocalFilePath, m_CurrentRemoteFilePath ) );
    m_CurrentLocalFilePath.clear();
    m_CurrentRemoteFilePath.clear();
}

void DialogUploadFile::giveUp( QString reason )
{
    if( m_CurrentRemoteFilePath.isEmpty() && m_UploadList.size() )
        m_CurrentRemoteFilePath = m_UploadList.front().second;
    onAbortedSlot( reason );
}

void DialogUploadFile::onStartNextFileUploadSlot()
{
    //Do we have any files to upload?
    if( m_UploadList.count() == 0 )
    {
        //Should we do the retry list now?
        if( m_RetryCount>0 && m_UploadRetryList.size() > 0 )
        {
            this->setWindowTitle( "Re-sending failed files." );
            m_UploadList.append( m_UploadRetryList );
            m_UploadRetryList.clear();
            m_RetryCount--;
        }else
        {
            //We are done, but say so when some files never made it
            QStringList failedFiles;
            for( const auto &failed : m_UploadRetryList )
                failedFiles.append( failed.second );
            cleanup();
            resetDialog();
            hide();
            if( failedFiles.size() )
            {
                QMessageBox errorBox( QMessageBox::Critical,
                                      QStringLiteral( "Error Uploading file" ),
                                      QStringLiteral( "These files could not be uploaded completely:\n" ) + failedFiles.join( '\n' ),
                                      QMessageBox::Ok,
                                      this );
                errorBox.exec();
            }
            emit allFilesUploadedSignal();
            return;
        }
    }

    //Show the GUI
    if( isHidden() )    show();

    //Take the first file at the head of the list
    QPair<QString,QString> filefileUpload = m_UploadList.front();
    m_UploadList.pop_front();
    m_CurrentLocalFilePath = filefileUpload.first;
    m_CurrentRemoteFilePath = filefileUpload.second;

    //Update gui
    ui->progressBar->setValue( 0 );
    ui->labelUpload->setText( "File: " + m_CurrentLocalFilePath );
    ui->labelFilesRemaining->setText( "Files: " + QString::number( m_UploadList.count() ) );

    //Start this upload
    DBGLOG << "Uploading " << m_CurrentLocalFilePath << " to  " << m_CurrentRemoteFilePath;
    emit startupUploadSignal( m_CurrentLocalFilePath, m_CurrentRemoteFilePath );
}

void DialogUploadFile::onStartNextDirectoryCreationSlot()
{
    //Check if we have more directories to create
    if( m_RemoteDirectories.size() == 0 )
    {
        //Let's kick off the upload of files now
        onStartNextFileUploadSlot();
        return;
    }

    //Update the gui
    ui->labelUpload->setText( "Creating Directory: " + m_CurrentRemoteFilePath );

    //Get the next directory to create
    m_CurrentLocalFilePath.clear();
    m_CurrentRemoteFilePath = m_RemoteDirectories.front();
    m_RemoteDirectories.pop_front();
    emit createDirectorySignal( m_CurrentRemoteFilePath );
}

void DialogUploadFile::onDirectoryCreateFailedSlot( QString message )
{
    QMessageBox errorBox( QMessageBox::Critical,
                          QStringLiteral( "Error Creating directory" ),
                          QStringLiteral( "We failed to create the directory " ) + m_CurrentRemoteFilePath + QLatin1Char( '\n' ) + message + QStringLiteral( ".  Upload aborted." ),
                          QMessageBox::Ok,
                          this );
    errorBox.exec();
    resetDialog();
    cleanup();
    hide();
}

void DialogUploadFile::onUploadFailedSlot( UploadThread::UploadFailureType type )
{
    Q_UNUSED( type )
    //The answer to a file that was cancelled in the meantime
    if( m_CurrentLocalFilePath.isEmpty() )
        return;

    //Now we should reschedule the upload
    m_UploadRetryList.append( QPair<QString,QString>( m_CurrentLocalFilePath, m_CurrentRemoteFilePath ) );
    DBGLOG << "Adding file " << m_CurrentLocalFilePath << " to the retry list.";
    onStartNextFileUploadSlot();
}

void DialogUploadFile::onAbortedSlot( QString reason )
{
    //Q_UNUSED( reason );
    //m_UploadRetryList.append( QPair<QString,QString>(m_CurrentLocalFilePath,m_CurrentRemoteFilePath) );
    //onStartNextFileUploadSlot();
    QMessageBox errorBox( QMessageBox::Critical,
                          QStringLiteral( "Error Uploading file" ),
                          QStringLiteral( "We failed upload the file " ) + m_CurrentRemoteFilePath + QLatin1Char( '\n' ) + reason + QStringLiteral( ".  Upload aborted." ),
                          QMessageBox::Ok,
                          this );
    errorBox.exec();
    resetDialog();
    cleanup();
    hide();
}

void DialogUploadFile::onProgressUpdate(quint8 procent, quint64 bytes, quint64 throughput)
{
    Q_UNUSED( bytes )
    ui->labelSpeed->setText( "speed: " + QString::number( throughput/1024 ) + "KB/s" );
    ui->progressBar->setValue( procent );
}

void DialogUploadFile::onOperationTimedOutSlot()
{
    DBGLOG << "Operation timedout";
    //If we are uploading, we should reconnect and then reschedule the current upload
    DBGLOG << "Reconnecting";
    ui->labelUpload->setText( "Operation timed out.  Retrying....." );

    //onDisconnectedFromHostSlot() connects again and reschedules the upload
    m_UploadThread.onDisconnectFromHostRequestedSlot();
}

void DialogUploadFile::cleanup()
{
    m_ReconnectTimer.stop();
    m_RemoteDirectories.clear();
    m_UploadList.clear();
    m_UploadRetryList.clear();
    m_CurrentLocalFilePath.clear();
    m_CurrentRemoteFilePath.clear();
}

