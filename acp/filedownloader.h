#ifndef FILEDOWNLOADER_H
#define FILEDOWNLOADER_H

#include "downloadthread.h"

#include <QElapsedTimer>
#include <QObject>
#include <memory>

class FileDownloader : public QObject
{
    Q_OBJECT
public:
    explicit FileDownloader( QString remoteSources, QString localDestination, QString remoteHost, QObject *parent = nullptr );
    ~FileDownloader();

    bool connectToHost();
    void disconnectFromHost();
    bool startDownload();
    void setRecursive( bool enabled );


public slots:
    void onDownloadCompletedSlot();
    void ondownloadProgressSlot( quint8 percent, quint64 progressBytes, quint64 throughput );
    void onDisconnectedFromServerSlot();
    void onConnectedToServerSlot();
    void onDirectoryListingSlot( QSharedPointer<DirectoryListing> listing );
    void onAbortSlot( QString reason );
    void onOperationTimedoutSlot();

signals:
    void downloadCompletedSignal();
    void startDownloadSignal( QString localPath, QString remotePath );
    void downloadAbortedSignal( QString reason );

private:
    bool getNextDirectory();
    void abortDownload( QString reason );
    QSharedPointer<DirectoryListing> getListing( QString remotePath );

private:
    std::unique_ptr<DownloadThread> m_DownloadThread;
    QString m_RemoteSource;
    QString m_RemoteSourceParent;
    QString m_LocalDestination;
    QHostAddress m_RemoteHost;
    QStringList m_RemoteDirectoriesToProcess;
    QMap<QString,QSharedPointer<DirectoryListing>> m_DownloadList;
    bool m_Recusive;
    QString m_CurrentRemotePath;
    QString m_CurrentLocalPath;
    QString m_FileMatchPattern;
    bool m_DisconnectRequested;
    bool m_GettingDirectory;
    bool m_Ended;               //completed with an error: ignore what comes after it
    int m_Retries;              //of the current file, after a timeout
    QElapsedTimer m_FileTimer;
};

#endif // FILEDOWNLOADER_H
