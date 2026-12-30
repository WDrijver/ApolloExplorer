#include "aboutdialog.h"
#include "ui_aboutdialog.h"
#include "protocolTypes.h"

AboutDialog::AboutDialog(QWidget *parent) :
    QDialog(parent),
    ui(new Ui::AboutDialog)
{
    ui->setupUi(this);
    //The text has @VERSION@ where the version number belongs
    ui->textBrowser->setHtml( ui->textBrowser->toHtml().replace( "@VERSION@", VERSION_STRING ) );
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
}

AboutDialog::~AboutDialog()
{
    delete ui;
}
