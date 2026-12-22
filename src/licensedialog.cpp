#include "licensedialog.h"
#include "uxmotion.h"
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

QString LicenseDialog::trText(const char *vi, const char *en) const {
 return QString::fromUtf8(english_ ? en : vi);
}

LicenseDialog::LicenseDialog(ga::LicenseManager *manager,
                             bool english,
                             bool darkTheme,
                             const QString &blockedFeature,
                             QWidget *parent)
 : QDialog(parent), manager_(manager), english_(english), dark_(darkTheme) {
 Q_UNUSED(blockedFeature);
 setWindowTitle(trText("GroundAtlas Desktop — Miễn phí Cộng đồng & Ủng hộ dự án",
                       "GroundAtlas Desktop — Free Community Edition & Support"));
 setMinimumWidth(520);
 setMaximumWidth(600);

 const QString bg = dark_ ? "#161616" : "#f7f7f7";
 const QString cardBg = dark_ ? "#1f1f1f" : "#ffffff";
 const QString ink = dark_ ? "#ebebeb" : "#1f1f1f";
 const QString muted = dark_ ? "#969696" : "#646464";
 const QString border = dark_ ? "#303030" : "#e5e5e5";
 const QString primaryBg = dark_ ? "#f5f5f5" : "#131313";
 const QString primaryFg = dark_ ? "#131313" : "#ffffff";
 const QString primaryHov = dark_ ? "#ffffff" : "#2d2d2d";
 const QString badgeBg = dark_ ? "#162d20" : "#eaf8ef";
 const QString badgeFg = dark_ ? "#6ee7b7" : "#15803d";

 setStyleSheet(QString(
  "QDialog { background:%1; color:%2; }"
  "QFrame#sup-card { background:%3; border:1px solid %4; border-radius:12px; }"
  "QLabel#muted { color:%5; font-size:12px; }"
  "QPushButton#accent-btn { background:%6; color:%7; border:none; border-radius:14px; min-height:20px; padding:7px 16px; font-weight:600; }"
  "QPushButton#accent-btn:hover { background:%8; }"
  "QPushButton#sec-btn { background:%3; color:%2; border:1px solid %4; border-radius:14px; min-height:20px; padding:6px 14px; font-weight:500; }"
  "QPushButton#sec-btn:hover { border-color:%6; }"
 ).arg(bg, ink, cardBg, border, muted, primaryBg, primaryFg, primaryHov));

 auto *root = new QVBoxLayout(this);
 root->setContentsMargins(18, 16, 18, 16);
 root->setSpacing(12);

 // 1. Community Non-Profit Status Card
 auto *statusCard = new QFrame(this);
 statusCard->setObjectName("sup-card");
 auto *sl = new QVBoxLayout(statusCard);
 sl->setContentsMargins(16, 14, 16, 14);
 sl->setSpacing(6);

 auto *badge = new QLabel(trText("● MIỄN PHÍ 100% · PHI LỢI NHUẬN CHO CỘNG ĐỒNG",
                                 "● 100% FREE · NON-PROFIT COMMUNITY EDITION"), statusCard);
 badge->setStyleSheet(QString("background:%1; color:%2; border-radius:10px; padding:4px 10px; font-size:11px; font-weight:700;")
                      .arg(badgeBg, badgeFg));
 badge->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);

 auto *headline = new QLabel(trText("Toàn bộ tính năng đã được mở khóa miễn phí",
                                    "All features are unlocked free for everyone"), statusCard);
 headline->setStyleSheet(QString("font-size:16px; font-weight:700; color:%1;").arg(ink));

 auto *desc = new QLabel(trText(
  "GroundAtlas Desktop v2.5.0 hoạt động phi lợi nhuận phục vụ sinh viên và kiến trúc sư. "
  "Bạn có thể sử dụng không giới hạn toàn bộ tính năng xuất SketchUp .SKP gốc, AutoCAD .DXF 21 lớp, "
  "Blender .BLEND, glTF PBR, OBJ/MTL, In 3D .STL, Vector .SVG 13 lớp, Cắt Laser, ảnh 4K/8K, nhập mô hình 3D và Massing — không cần mã kích hoạt.\n\n"
  "Cảm ơn sâu sắc những người dùng đầu tiên (Early Supporters) đã ủng hộ và đồng hành để dự án đạt được chất lượng như hôm nay.",
  "GroundAtlas Desktop v2.5.0 is now a 100% free, non-profit tool for architecture students and practitioners. "
  "Every feature — native .SKP, 21-layer AutoCAD .DXF, Blender .BLEND, PBR .GLB, OBJ/MTL, 3D-print .STL, 13-layer SVG, Laser Cut, 4K/8K renders, 3D import & Massing — is completely unlocked with no license key required.\n\n"
  "Special thanks to our Early Supporters who backed the project from day one."), statusCard);
 desc->setObjectName("muted");
 desc->setWordWrap(true);

 sl->addWidget(badge);
 sl->addWidget(headline);
 sl->addWidget(desc);
 root->addWidget(statusCard);

 // 2. Optional Voluntary Support Card (Buy Me a Coffee / VietQR)
 auto *donateCard = new QFrame(this);
 donateCard->setObjectName("sup-card");
 auto *dl = new QHBoxLayout(donateCard);
 dl->setContentsMargins(16, 14, 16, 14);
 dl->setSpacing(16);

 qrImgLbl_ = new QLabel(donateCard);
 qrImgLbl_->setFixedSize(168, 168);
 qrImgLbl_->setAlignment(Qt::AlignCenter);
 qrImgLbl_->setStyleSheet(QString("background:#ffffff; border:1px solid %1; border-radius:10px; color:#555555; font-size:11px;").arg(border));
 qrImgLbl_->setText(trText("Đang tải mã VietQR…", "Loading VietQR…"));
 dl->addWidget(qrImgLbl_, 0, Qt::AlignTop);

 auto *infoCol = new QVBoxLayout();
 infoCol->setSpacing(6);
 auto *dTitle = new QLabel(trText("Mời ly cà phê ủng hộ dự án (Tự nguyện)",
                                  "Buy the author a coffee (Optional)"), donateCard);
 dTitle->setStyleSheet(QString("font-size:13.5px; font-weight:700; color:%1;").arg(ink));

 auto *dNote = new QLabel(trText(
  "Hoàn toàn không bắt buộc. Mọi đóng góp tùy tâm đều được dùng để duy trì tên miền, máy chủ dữ liệu bản đồ và phát triển tiếp các bản cập nhật miễn phí.",
  "Completely optional. Voluntary contributions help cover domain, map infrastructure, and continued free updates."), donateCard);
 dNote->setObjectName("muted");
 dNote->setWordWrap(true);

 auto *bankInfo = new QLabel(trText(
  "Ngân hàng: <b>MB Bank (Quân Đội)</b><br>"
  "Số tài khoản: <b>0978786930</b><br>"
  "Chủ tài khoản: <b>BACH THAI KHANG</b><br>"
  "Nội dung: <b>UNG HO GROUNDATLAS</b>",
  "Bank: <b>MB Bank (Vietnam · BIN 970422)</b><br>"
  "Account No: <b>0978786930</b><br>"
  "Account Name: <b>BACH THAI KHANG</b><br>"
  "Note: <b>UNG HO GROUNDATLAS</b>"), donateCard);
 bankInfo->setTextFormat(Qt::RichText);
 bankInfo->setTextInteractionFlags(Qt::TextSelectableByMouse);
 bankInfo->setStyleSheet(QString("font-size:12px; color:%1; line-height:1.45;").arg(ink));

 auto *btnRow = new QHBoxLayout();
 btnRow->setSpacing(8);
 auto *copyStkBtn = new QPushButton(trText("Sao chép STK", "Copy Account"), donateCard);
 copyStkBtn->setObjectName("accent-btn");
 connect(copyStkBtn, &QPushButton::clicked, this, [copyStkBtn, this] {
  if (auto *cb = QApplication::clipboard()) cb->setText(QStringLiteral("0978786930"));
  copyStkBtn->setText(trText("✓ Đã sao chép STK", "✓ Copied!"));
 });

 auto *ghBtn = new QPushButton(trText("Trang GitHub dự án ↗", "Project GitHub ↗"), donateCard);
 ghBtn->setObjectName("sec-btn");
 connect(ghBtn, &QPushButton::clicked, this, [] {
  QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/hienkhang2004-coder/GroundAtlas")));
 });

 btnRow->addWidget(copyStkBtn);
 btnRow->addWidget(ghBtn);
 btnRow->addStretch();

 infoCol->addWidget(dTitle);
 infoCol->addWidget(dNote);
 infoCol->addWidget(bankInfo);
 infoCol->addSpacing(4);
 infoCol->addLayout(btnRow);
 infoCol->addStretch();
 dl->addLayout(infoCol, 1);
 root->addWidget(donateCard);

 // Footer row
 auto *foot = new QHBoxLayout();
 auto *verLbl = new QLabel(QString("GroundAtlas Desktop v%1 · 100% Free").arg(
  QCoreApplication::applicationVersion().isEmpty() ? QStringLiteral("2.5.0") : QCoreApplication::applicationVersion()), this);
 verLbl->setObjectName("muted");
 auto *closeBtn = new QPushButton(trText("Đóng", "Close"), this);
 closeBtn->setObjectName("sec-btn");
 closeBtn->setFixedWidth(96);
 connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
 foot->addWidget(verLbl);
 foot->addStretch();
 foot->addWidget(closeBtn);
 root->addLayout(foot);

 // Async load VietQR image (zero blocking; graceful offline fallback)
 net_ = new QNetworkAccessManager(this);
 QNetworkRequest req{QUrl(QStringLiteral("https://img.vietqr.io/image/970422-0978786930-compact2.png?addInfo=UNG%20HO%20GROUNDATLAS&accountName=BACH%20THAI%20KHANG"))};
 req.setTransferTimeout(6000);
 auto *reply = net_->get(req);
 connect(reply, &QNetworkReply::finished, this, [this, reply] {
  const QByteArray bytes = (reply->error() == QNetworkReply::NoError) ? reply->readAll() : QByteArray{};
  reply->deleteLater();
  QPixmap pm;
  if (!bytes.isEmpty() && pm.loadFromData(bytes)) {
   qrImgLbl_->setPixmap(pm.scaled(160, 160, Qt::KeepAspectRatio, Qt::SmoothTransformation));
  } else {
   qrImgLbl_->setText(trText("MB Bank\n0978786930\nBACH THAI KHANG", "MB Bank\n0978786930\nBACH THAI KHANG"));
  }
 });

 ux::attachDialogFadeIn(this);
}

// ═══════════════════════════════════════════════════════════════════════════
// Open-Source & Data Attribution Licenses Dialog (LGPLv3 / BSD / ODbL Compliance)
// ═══════════════════════════════════════════════════════════════════════════
OpenSourceLicensesDialog::OpenSourceLicensesDialog(bool english, bool darkTheme, QWidget *parent)
 : QDialog(parent) {
 setWindowTitle(QString::fromUtf8(english ? "Open-Source & Data Licenses" : "Giấy phép Nguồn mở & Dữ liệu"));
 resize(640, 500);
 const QString bg = darkTheme ? "#1b1b1b" : "#f8f8f8";
 const QString card = darkTheme ? "#222222" : "#ffffff";
 const QString ink = darkTheme ? "#ebebeb" : "#222222";
 const QString border = darkTheme ? "#343434" : "#e1e1e1";
 setStyleSheet(QString("QDialog{background:%1;color:%2;} QPlainTextEdit{background:%3;color:%2;border:1px solid %4;border-radius:10px;padding:10px;font-family:Consolas,monospace;font-size:12px;}")
  .arg(bg, ink, card, border));

 auto *lay = new QVBoxLayout(this);
 lay->setContentsMargins(16, 14, 16, 14);
 lay->setSpacing(10);

 auto *head = new QLabel(QString::fromUtf8(english
  ? "GroundAtlas Desktop 2.5.0 — Third-Party Software & Map Data Notices"
  : "GroundAtlas Desktop 2.5.0 — Thông báo Bản quyền Thư viện & Dữ liệu Bản đồ"), this);
 head->setStyleSheet("font-size:14px;font-weight:700;");
 lay->addWidget(head);

 auto *box = new QPlainTextEdit(this);
 box->setReadOnly(true);
 box->setPlainText(QString::fromUtf8(
  "1. Qt 6.8.3 (LGPL v3)\n"
  "   Copyright (C) The Qt Company Ltd.\n"
  "   Dynamically linked via shared libraries (Qt6Core.dll, Qt6Gui.dll, Qt6Widgets.dll,\n"
  "   Qt6OpenGL.dll, Qt6OpenGLWidgets.dll, Qt6Network.dll, Qt6Svg.dll, Qt6Concurrent.dll).\n"
  "   Licensed under GNU Lesser General Public License v3 (https://www.gnu.org/licenses/lgpl-3.0.html).\n"
  "   Users may replace the dynamically linked Qt libraries with compatible LGPLv3 builds.\n\n"
  "2. MapLibre Native for Qt 3.0 (BSD 2-Clause)\n"
  "   Copyright (c) MapLibre contributors & Mapbox, Inc.\n"
  "   Licensed under the 2-Clause BSD License (https://github.com/maplibre/maplibre-native-qt).\n\n"
  "3. Monocypher 4.0.2 + RFC 8032 Ed25519 (CC0 1.0 / BSD 2-Clause)\n"
  "   Copyright (c) 2017-2023 Loup Vaillant.\n"
  "   Dual-licensed under CC0-1.0 and BSD-2-Clause (https://monocypher.org).\n\n"
  "4. Mapbox Earcut (ISC License)\n"
  "   Copyright (c) 2015, Mapbox.\n"
  "   Licensed under the ISC License (https://github.com/mapbox/earcut.hpp).\n\n"
  "5. OpenStreetMap Data & OpenFreeMap Tiles (ODbL 1.0)\n"
  "   Map data © OpenStreetMap contributors, available under the Open Database License (ODbL 1.0).\n"
  "   https://www.openstreetmap.org/copyright\n\n"
  "6. SketchUp C API Integration\n"
  "   Direct .SKP import/export loads the locally installed SketchUpAPI.dll from the user's own\n"
  "   SketchUp installation at runtime. GroundAtlas does not redistribute Trimble binaries.\n\n"
  "7. Custom XYZ Planning Tile Overlays\n"
  "   User-configured XYZ raster tile overlays load directly from the URL specified by the user.\n"
  "   Users are responsible for ensuring appropriate rights to any third-party tile sources they configure.\n"
 ));
 lay->addWidget(box, 1);

 auto *closeBtn = new QPushButton(QString::fromUtf8(english ? "Close" : "Đóng"), this);
 closeBtn->setFixedWidth(100);
 connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
 auto *row = new QHBoxLayout();
 row->addStretch();
 row->addWidget(closeBtn);
 lay->addLayout(row);
 ux::attachDialogFadeIn(this);
}
