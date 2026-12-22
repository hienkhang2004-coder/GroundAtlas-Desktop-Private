#pragma once
#include "license.h"
#include <QDialog>

class QLabel;
class QNetworkAccessManager;

class LicenseDialog : public QDialog {
 Q_OBJECT
public:
 LicenseDialog(ga::LicenseManager *manager,
               bool english,
               bool darkTheme,
               const QString &blockedFeature = {},
               QWidget *parent = nullptr);

private:
 ga::LicenseManager *manager_ = nullptr;
 bool english_ = false;
 bool dark_ = false;
 QLabel *qrImgLbl_ = nullptr;
 QNetworkAccessManager *net_ = nullptr;

 QString trText(const char *vi, const char *en) const;
};

class OpenSourceLicensesDialog : public QDialog {
 Q_OBJECT
public:
 OpenSourceLicensesDialog(bool english, bool darkTheme, QWidget *parent = nullptr);
};
