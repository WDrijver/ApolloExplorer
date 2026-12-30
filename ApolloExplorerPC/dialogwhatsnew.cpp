#include "dialogwhatsnew.h"
#include "ui_dialogwhatsnew.h"
#include "protocolTypes.h"

DialogWhatsNew::DialogWhatsNew(QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::DialogWhatsNew)
{
    ui->setupUi(this);
    //The text has @VERSION@ where the version number belongs
    ui->textBrowser->setHtml( ui->textBrowser->toHtml().replace( "@VERSION@", VERSION_STRING ) );
}

DialogWhatsNew::~DialogWhatsNew()
{
    delete ui;
}
