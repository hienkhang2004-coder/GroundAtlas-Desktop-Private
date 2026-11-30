#include "report.h"
#include "analysis.h"
#include "planpainter.h"
#include <QJsonArray>
#include <QLocale>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QPdfWriter>
#include <QSaveFile>
#include <QTextStream>
#include <algorithm>
#include <cmath>

namespace ga {
namespace {

void writeDxfPolyMm(QTextStream &s, const QPolygonF &ring, const QString &layer, double scaleToMm, double ox, double oy, bool closed) {
 int n = ring.size();
 if (closed && n > 1 && ring.first() == ring.last()) --n;
 if (n < 2) return;
 s << "0\nLWPOLYLINE\n8\n" << layer << "\n90\n" << n << "\n70\n" << (closed ? 1 : 0) << "\n";
 for (int i = 0; i < n; ++i) {
  s << "10\n" << QString::number(ox + ring[i].x() * scaleToMm, 'f', 3)
    << "\n20\n" << QString::number(oy + ring[i].y() * scaleToMm, 'f', 3) << "\n";
 }
}

void writeDxfTextMm(QTextStream &s, double x, double y, double h, const QString &text, const QString &layer) {
 s << "0\nTEXT\n8\n" << layer
   << "\n10\n" << QString::number(x, 'f', 3)
   << "\n20\n" << QString::number(y, 'f', 3)
   << "\n40\n" << QString::number(h, 'f', 2)
   << "\n1\n" << text << "\n";
}

double laserRoadWidthM(const Feature &f) {
 QString hw = f.tags.value(QStringLiteral("highway")).toString().toLower();
 if (hw.isEmpty()) hw = f.properties.value(QStringLiteral("highway")).toString().toLower();
 if (hw == "motorway" || hw == "trunk") return 14.0;
 if (hw == "primary") return 11.5;
 if (hw == "secondary") return 9.5;
 if (hw == "tertiary") return 7.5;
 if (hw == "residential" || hw == "unclassified" || hw == "living_street") return 5.5;
 if (hw == "service") return 3.8;
 if (hw == "footway" || hw == "pedestrian" || hw == "path" || hw == "cycleway" || hw == "steps") return 2.4;
 return 5.5;
}

struct LaserCutGeometry {
 QPolygonF boundary;
 QVector<QPolygonF> roadCurbs;
 QVector<QPolygonF> waterRings;
 QVector<QPolygonF> bldLow;   // < 10 m (1-3 floors)
 QVector<QPolygonF> bldMid;   // 10-24 m (4-7 floors)
 QVector<QPolygonF> bldHigh;  // >= 24 m (8+ floors)
};

LaserCutGeometry prepareLaserGeometry(const Project &project, const LaserCutOptions &opts) {
 LaserCutGeometry g;
 g.boundary = project.site.boundary;
 QPainterPath siteClip;
 siteClip.setFillRule(Qt::WindingFill);
 if (g.boundary.size() >= 3) siteClip.addPolygon(g.boundary);
 siteClip.closeSubpath();

 if (opts.engraveRoads) {
  QPainterPath mergedRoads;
  mergedRoads.setFillRule(Qt::WindingFill);
  for (const auto &f : project.features) {
   if (f.layer != "roads" || f.geometry != Geometry::Line || f.rings.isEmpty()) continue;
   const double w = laserRoadWidthM(f);
   if (w < 2.8) continue;
   QPainterPathStroker st;
   st.setWidth(w);
   st.setCapStyle(Qt::RoundCap);
   st.setJoinStyle(Qt::RoundJoin);
   for (const auto &r : f.rings) {
    if (r.size() < 2) continue;
    QPainterPath lp;
    lp.moveTo(r.first());
    for (int i = 1; i < r.size(); ++i) lp.lineTo(r[i]);
    mergedRoads.addPath(st.createStroke(lp));
   }
  }
  if (!mergedRoads.isEmpty()) {
   QPainterPath clipped = siteClip.isEmpty() ? mergedRoads.simplified() : mergedRoads.simplified().intersected(siteClip);
   for (const auto &poly : clipped.toSubpathPolygons()) {
    if (poly.size() >= 3 && std::abs(ringArea(poly)) > 12.0) g.roadCurbs.append(poly);
   }
  }
 }

 if (opts.includeWater) {
  QPainterPath waterPath;
  waterPath.setFillRule(Qt::OddEvenFill);
  for (const auto &f : project.features) {
   if (f.layer != "water" || f.geometry != Geometry::Polygon || f.rings.isEmpty()) continue;
   QPainterPath fp;
   fp.setFillRule(Qt::OddEvenFill);
   for (const auto &r : f.rings) if (r.size() >= 3) { fp.addPolygon(r); fp.closeSubpath(); }
   waterPath.addPath(fp);
  }
  if (!waterPath.isEmpty()) {
   QPainterPath clipped = siteClip.isEmpty() ? waterPath.simplified() : waterPath.simplified().intersected(siteClip);
   for (const auto &poly : clipped.toSubpathPolygons()) {
    if (poly.size() >= 3 && std::abs(ringArea(poly)) > 20.0) g.waterRings.append(poly);
   }
  }
 }

 for (const auto &f : project.features) {
  if (!f.building() || f.geometry != Geometry::Polygon || f.rings.isEmpty()) continue;
  const double h = f.knownHeight() ? f.height : 9.0;
  auto &bucket = (h >= 24.0) ? g.bldHigh : (h >= 10.0 ? g.bldMid : g.bldLow);
  for (const auto &r : f.rings) {
   if (r.size() >= 3 && std::abs(ringArea(r)) > 4.0) bucket.append(r);
  }
 }
 return g;
}

QString xmlEscLaser(const QString &s) {
 QString out;
 out.reserve(s.size() + 8);
 for (const QChar ch : s) {
  if (ch == '&') out += QStringLiteral("&amp;");
  else if (ch == '<') out += QStringLiteral("&lt;");
  else if (ch == '>') out += QStringLiteral("&gt;");
  else if (ch == '"') out += QStringLiteral("&quot;");
  else out += ch;
 }
 return out;
}

void drawPlanInRect(QPainter &p, const Project &project, const QVector<Layer> &layers, const Palette &pal, const QString &diagram, const QRectF &rect) {
 const auto bounds = project.site.boundary.boundingRect();
 const double sc = std::min(rect.width() / std::max(1.0, bounds.width()), rect.height() / std::max(1.0, bounds.height()));
 const auto ptFn = [&](QPointF v) {
  return rect.center() + QPointF((v.x() - bounds.center().x()) * sc, -(v.y() - bounds.center().y()) * sc);
 };
 p.save();
 p.setClipRect(rect);
 p.fillRect(rect, pal.paper);
 paintPlan(p, project, layers, pal, diagram, ptFn, sc, true, -1, false);
 p.setPen(QPen(QColor("#dad6ce"), 1));
 p.setBrush(Qt::NoBrush);
 p.drawRect(rect.adjusted(0.5, 0.5, -0.5, -0.5));
 p.restore();
}

} // namespace

bool exportLaserCutDxf(const Project &project, const LaserCutOptions &opts, const QString &filePath) {
 if (project.features.isEmpty() || opts.scaleDenom <= 1.0) return false;
 QSaveFile out(filePath);
 if (!out.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
 QTextStream s(&out);
 s.setEncoding(QStringConverter::Utf8);
 s.setRealNumberNotation(QTextStream::FixedNotation);
 s.setRealNumberPrecision(3);

 const auto g = prepareLaserGeometry(project, opts);
 const double mmPerM = 1000.0 / opts.scaleDenom;
 const QRectF br = g.boundary.boundingRect();
 const double halfW = std::max(10.0, br.width() * 0.5 * mmPerM);
 const double halfH = std::max(10.0, br.height() * 0.5 * mmPerM);
 const double ox = halfW + 15.0;
 const double oy = halfH + 22.0;

 s << "0\nSECTION\n2\nHEADER\n9\n$ACADVER\n1\nAC1015\n9\n$INSUNITS\n70\n4\n9\n$MEASUREMENT\n70\n1\n0\nENDSEC\n";
 s << "0\nSECTION\n2\nTABLES\n0\nTABLE\n2\nLAYER\n70\n7\n"
   << "0\nLAYER\n2\nLASER_CUT_BOUNDARY\n70\n0\n62\n1\n6\nCONTINUOUS\n"
   << "0\nLAYER\n2\nLASER_CUT_BLD_LOW\n70\n0\n62\n1\n6\nCONTINUOUS\n"
   << "0\nLAYER\n2\nLASER_CUT_BLD_MID\n70\n0\n62\n6\n6\nCONTINUOUS\n"
   << "0\nLAYER\n2\nLASER_CUT_BLD_HIGH\n70\n0\n62\n30\n6\nCONTINUOUS\n"
   << "0\nLAYER\n2\nLASER_ENGRAVE_ROADS\n70\n0\n62\n5\n6\nCONTINUOUS\n"
   << "0\nLAYER\n2\nLASER_ENGRAVE_WATER\n70\n0\n62\n4\n6\nCONTINUOUS\n"
   << "0\nLAYER\n2\nLASER_ENGRAVE_LABELS\n70\n0\n62\n3\n6\nCONTINUOUS\n"
   << "0\nENDTAB\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n";

 // Sheet 1: Baseplate boundary + Boolean-merged road curbs + clipped water engraving
 writeDxfPolyMm(s, g.boundary, "LASER_CUT_BOUNDARY", mmPerM, ox, oy, true);
 for (const auto &r : g.roadCurbs) writeDxfPolyMm(s, r, "LASER_ENGRAVE_ROADS", mmPerM, ox, oy, true);
 for (const auto &r : g.waterRings) writeDxfPolyMm(s, r, "LASER_ENGRAVE_WATER", mmPerM, ox, oy, true);
 writeDxfTextMm(s, ox - halfW, oy - halfH - 9.0, 3.2,
                QString("%1  |  BASEPLATE  1:%2  (RED=CUT, BLUE=ENGRAVE)").arg(project.site.name).arg(qRound(opts.scaleDenom)),
                "LASER_ENGRAVE_LABELS");

 // Sheet 2 (shifted right if separateBaseplate): 3 height-tiered building cut layers for multi-layer maquettes
 const double bx = opts.separateBaseplate ? (ox + halfW * 2.0 + 25.0) : ox;
 if (opts.separateBaseplate) {
  writeDxfPolyMm(s, g.boundary, "LASER_CUT_BOUNDARY", mmPerM, bx, oy, true);
  writeDxfTextMm(s, bx - halfW, oy - halfH - 9.0, 3.2,
                 QString("BUILDINGS BY HEIGHT TIER  |  LOW <10m (RED)  MID 10-24m (MAG)  HIGH >=24m (ORG)"),
                 "LASER_ENGRAVE_LABELS");
 }
 for (const auto &r : g.bldLow) writeDxfPolyMm(s, r, "LASER_CUT_BLD_LOW", mmPerM, bx, oy, true);
 for (const auto &r : g.bldMid) writeDxfPolyMm(s, r, "LASER_CUT_BLD_MID", mmPerM, bx, oy, true);
 for (const auto &r : g.bldHigh) writeDxfPolyMm(s, r, "LASER_CUT_BLD_HIGH", mmPerM, bx, oy, true);

 s << "0\nENDSEC\n0\nEOF\n";
 s.flush();
 return out.commit();
}

bool exportLaserCutSvg(const Project &project, const LaserCutOptions &opts, const QString &filePath) {
 if (project.features.isEmpty() || opts.scaleDenom <= 1.0) return false;
 QSaveFile out(filePath);
 if (!out.open(QIODevice::WriteOnly | QIODevice::Text)) return false;

 const auto g = prepareLaserGeometry(project, opts);
 const double mmPerM = 1000.0 / opts.scaleDenom;
 const QRectF br = g.boundary.boundingRect();
 const double siteW = std::max(20.0, br.width() * mmPerM);
 const double siteH = std::max(20.0, br.height() * mmPerM);
 const double pad = 14.0;
 const double sheetGap = 18.0;
 const double totalW = opts.separateBaseplate ? (pad * 2.0 + siteW * 2.0 + sheetGap) : std::max(opts.sheetWidthMm, siteW + pad * 2.0);
 const double totalH = std::max(siteH + pad * 2.0 + 14.0, opts.separateBaseplate ? (siteH + pad * 2.0 + 14.0) : opts.sheetHeightMm);

 const double cx1 = opts.separateBaseplate ? (pad + siteW * 0.5) : (totalW * 0.5);
 const double cy = pad + siteH * 0.5;
 const double cx2 = opts.separateBaseplate ? (pad + siteW + sheetGap + siteW * 0.5) : cx1;
 const QPointF bc = br.center();

 auto mapPts = [&](const QPolygonF &ring, double cx) -> QString {
  int n = ring.size();
  if (n > 1 && ring.first() == ring.last()) --n;
  QString outPts;
  outPts.reserve(n * 16);
  for (int i = 0; i < n; ++i) {
   const double px = cx + (ring[i].x() - bc.x()) * mmPerM;
   const double py = cy - (ring[i].y() - bc.y()) * mmPerM;
   if (i > 0) outPts += ' ';
   outPts += QString::number(px, 'f', 3) + ',' + QString::number(py, 'f', 3);
  }
  return outPts;
 };

 QTextStream s(&out);
 s.setEncoding(QStringConverter::Utf8);
 s << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
 s << QString("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%1mm\" height=\"%2mm\" viewBox=\"0 0 %1 %2\">\n")
       .arg(totalW, 0, 'f', 2).arg(totalH, 0, 'f', 2);
 s << "  <title>" << xmlEscLaser(project.site.name + QString(" Laser Cut 1:%1").arg(qRound(opts.scaleDenom))) << "</title>\n";
 s << "  <desc>True 1:1 millimetre laser fabrication file. Hairline 0.05mm strokes: Red/Magenta/Orange=CUT, Blue/Cyan/Green=ENGRAVE.</desc>\n";

 // Layer 1: Road Curb Engraving (Blue hairline #0055ff)
 s << "  <g id=\"LASER_ENGRAVE_ROADS\" fill=\"none\" stroke=\"#0055ff\" stroke-width=\"0.08\">\n";
 for (const auto &r : g.roadCurbs) {
  if (r.size() >= 3) s << "    <polygon points=\"" << mapPts(r, cx1) << "\"/>\n";
 }
 s << "  </g>\n";

 // Layer 2: Water Engraving (Cyan hairline #0099cc)
 s << "  <g id=\"LASER_ENGRAVE_WATER\" fill=\"none\" stroke=\"#0099cc\" stroke-width=\"0.08\">\n";
 for (const auto &r : g.waterRings) {
  if (r.size() >= 3) s << "    <polygon points=\"" << mapPts(r, cx1) << "\"/>\n";
 }
 s << "  </g>\n";

 // Layer 3: Site Boundary Cut (Pure Red #ff0000)
 s << "  <g id=\"LASER_CUT_BOUNDARY\" fill=\"none\" stroke=\"#ff0000\" stroke-width=\"0.08\">\n";
 if (g.boundary.size() >= 3) {
  s << "    <polygon points=\"" << mapPts(g.boundary, cx1) << "\"/>\n";
  if (opts.separateBaseplate) s << "    <polygon points=\"" << mapPts(g.boundary, cx2) << "\"/>\n";
 }
 s << "  </g>\n";

 // Layer 4-6: Buildings separated into 3 height tiers for layered cardboard/acrylic assembly
 s << "  <g id=\"LASER_CUT_BLD_LOW\" fill=\"none\" stroke=\"#ff0000\" stroke-width=\"0.08\">\n";
 for (const auto &r : g.bldLow) s << "    <polygon points=\"" << mapPts(r, cx2) << "\"/>\n";
 s << "  </g>\n";
 s << "  <g id=\"LASER_CUT_BLD_MID\" fill=\"none\" stroke=\"#d4006a\" stroke-width=\"0.08\">\n";
 for (const auto &r : g.bldMid) s << "    <polygon points=\"" << mapPts(r, cx2) << "\"/>\n";
 s << "  </g>\n";
 s << "  <g id=\"LASER_CUT_BLD_HIGH\" fill=\"none\" stroke=\"#ff5a00\" stroke-width=\"0.08\">\n";
 for (const auto &r : g.bldHigh) s << "    <polygon points=\"" << mapPts(r, cx2) << "\"/>\n";
 s << "  </g>\n";

 // Layer 7: Sheet Labels & Scale (Green engrave #009944)
 s << "  <g id=\"LASER_ENGRAVE_LABELS\" fill=\"#009944\" font-family=\"Segoe UI, Arial, sans-serif\" font-size=\"3.2\">\n";
 s << QString("    <text x=\"%1\" y=\"%2\">%3 · BASEPLATE 1:%4 (1:1 mm)</text>\n")
       .arg(cx1 - siteW * 0.5, 0, 'f', 2).arg(cy + siteH * 0.5 + 7.5, 0, 'f', 2)
       .arg(xmlEscLaser(project.site.name)).arg(qRound(opts.scaleDenom));
 if (opts.separateBaseplate) {
  s << QString("    <text x=\"%1\" y=\"%2\">BUILDINGS: LOW &lt;10m (RED) · MID 10-24m (MAG) · HIGH &gt;=24m (ORG)</text>\n")
        .arg(cx2 - siteW * 0.5, 0, 'f', 2).arg(cy + siteH * 0.5 + 7.5, 0, 'f', 2);
 }
 s << "  </g>\n";
 s << "</svg>\n";
 s.flush();
 return out.commit();
}

bool exportSiteReportPdf(const Project &project,
                         const QVector<Layer> &layers,
                         const Palette &palette,
                         const QString &climateFile,
                         const QString &envDir,
                         bool english,
                         const QString &filePath,
                         const PlotDesign *plot,
                         const MassingConfig *massing) {
 if (project.features.isEmpty()) return false;
 QSaveFile out(filePath);
 if (!out.open(QIODevice::WriteOnly)) return false;

 QPdfWriter writer(&out);
 writer.setPageSize(QPageSize(QPageSize::A3));
 writer.setPageOrientation(QPageLayout::Landscape);
 writer.setResolution(120);
 writer.setTitle(project.site.name + " — Site Intelligence Report");
 writer.setCreator("GroundAtlas Desktop 2.2.0 · Pure C++/Qt");

 QPainter p(&writer);
 if (!p.isActive()) return false;
 p.setRenderHint(QPainter::Antialiasing);

 const double W = writer.width(), H = writer.height();
 const auto tr = [&](const char *vi, const char *en) { return QString::fromUtf8(english ? en : vi); };
 const QLocale loc(english ? "en_US" : "vi_VN");
 const auto stats = project.stats();
 const auto bAnalysis = buildingAnalysis(project);

 auto drawHeader = [&](const QString &kicker, const QString &title, int pageNo) {
  p.fillRect(QRectF(0, 0, W, H), QColor("#faf9f8"));
  p.setPen(QColor("#9e5a40"));
  p.setFont(QFont("Segoe UI", 9, QFont::Bold));
  p.drawText(QRectF(60, 40, W - 200, 20), Qt::AlignLeft, kicker);
  p.setPen(QColor("#1a1918"));
  p.setFont(QFont("Segoe UI", 22, QFont::DemiBold));
  p.drawText(QRectF(60, 62, W - 200, 38), Qt::AlignLeft, title);
  p.setPen(QColor("#75736f"));
  p.setFont(QFont("Segoe UI", 9));
  p.drawText(QRectF(W - 220, 48, 160, 24), Qt::AlignRight, QString("GROUNDATLAS · 0%1 / 03").arg(pageNo));
  p.setPen(QPen(QColor("#dfdcd5"), 1.2));
  p.drawLine(QPointF(60, 112), QPointF(W - 60, 112));
 };

 auto drawFooter = [&]() {
  p.setPen(QColor("#75736f"));
  p.setFont(QFont("Segoe UI", 8));
  p.drawText(QRectF(60, H - 46, W - 120, 28), Qt::AlignLeft | Qt::AlignVCenter,
             project.site.name + " · " + project.source["attribution"].toString("OpenStreetMap / Overture / GroundAtlas Native"));
 };

 // ── PAGE 1: Executive Overview + Hero Master Plan + Metrics ──
 drawHeader(tr("01 / HỒ SƠ PHÂN TÍCH KHU ĐẤT", "01 / SITE INTELLIGENCE REPORT"), project.site.name, 1);
 const QRectF heroRect(60, 136, W * 0.60, H - 210);
 drawPlanInRect(p, project, layers, palette, "context", heroRect);

 const double colX = heroRect.right() + 36;
 const double colW = W - 60 - colX;
 const double siteArea = std::max(1.0, std::abs(ringArea(project.site.boundary)));
 const double bcr = 100.0 * stats.footprintArea / siteArea;

 const QVector<QPair<QString, QString>> cards = {
  {loc.toString(stats.buildings), tr("Tổng công trình", "Total buildings")},
  {loc.toString(bcr, 'f', 1) + "%", tr("Mật độ xây dựng (BCR)", "Building coverage (BCR)")},
  {stats.knownHeights ? loc.toString(stats.meanHeight, 'f', 1) + " m" : "—", tr("Chiều cao trung bình", "Mean building height")},
  {stats.knownHeights ? loc.toString(stats.maxHeight, 'f', 1) + " m" : "—", tr("Công trình cao nhất", "Tallest building")},
 };
 double cy = 136;
 for (int i = 0; i < cards.size(); ++i) {
  const double cx = colX + (i % 2) * (colW * 0.5 + 8);
  const double cw = colW * 0.5 - 8;
  const QRectF cr(cx, cy + (i / 2) * 108, cw, 94);
  p.setPen(QPen(QColor("#e3e0d9"), 1));
  p.setBrush(Qt::white);
  p.drawRoundedRect(cr, 10, 10);
  p.setPen(QColor("#1a1918"));
  p.setFont(QFont("Segoe UI", 22, QFont::Bold));
  p.drawText(cr.adjusted(16, 14, -12, -38), Qt::AlignLeft | Qt::AlignVCenter, cards[i].first);
  p.setPen(QColor("#75736f"));
  p.setFont(QFont("Segoe UI", 9.5));
  p.drawText(cr.adjusted(16, 56, -12, -10), Qt::AlignLeft | Qt::AlignVCenter, cards[i].second);
 }

 // Height distribution bar chart on right side of Page 1
 const QRectF histRect(colX, cy + 236, colW, 250);
 p.setPen(QPen(QColor("#e3e0d9"), 1));
 p.setBrush(Qt::white);
 p.drawRoundedRect(histRect, 10, 10);
 p.setPen(QColor("#1a1918"));
 p.setFont(QFont("Segoe UI", 10.5, QFont::DemiBold));
 p.drawText(histRect.adjusted(16, 12, -16, -210), Qt::AlignLeft, tr("PHÂN BỐ CHIỀU CAO CÔNG TRÌNH (m)", "BUILDING HEIGHT DISTRIBUTION (m)"));
 const auto bins = bAnalysis["height_bins"].toArray();
 const QStringList binLabels = {"<5", "5–10", "10–20", "20–40", "40–80", "≥80"};
 double maxBin = 1.0;
 for (const auto &b : bins) maxBin = std::max(maxBin, b.toDouble());
 const double plotL = histRect.left() + 24, plotR = histRect.right() - 24, plotB = histRect.bottom() - 42, plotH = 148;
 const double slot = (plotR - plotL) / 6.0;
 for (int i = 0; i < 6 && i < bins.size(); ++i) {
  const double v = bins[i].toDouble();
  const double bh = (v / maxBin) * plotH;
  const QRectF bar(plotL + i * slot + 8, plotB - bh, slot - 16, bh);
  p.setPen(Qt::NoPen);
  p.setBrush(QColor("#2c2a28"));
  p.drawRoundedRect(bar, 3, 3);
  p.setPen(QColor("#5f5c57"));
  p.setFont(QFont("Segoe UI", 8.5));
  p.drawText(QRectF(plotL + i * slot, plotB + 6, slot, 20), Qt::AlignCenter, binLabels[i]);
  if (v > 0) p.drawText(QRectF(plotL + i * slot, plotB - bh - 20, slot, 18), Qt::AlignCenter, QString::number(int(v)));
 }

 // Notes block
 const QRectF notesRect(colX, histRect.bottom() + 20, colW, heroRect.bottom() - histRect.bottom() - 20);
 if (notesRect.height() > 60) {
  p.setPen(QPen(QColor("#e3e0d9"), 1));
  p.setBrush(Qt::white);
  p.drawRoundedRect(notesRect, 10, 10);
  p.setPen(QColor("#1a1918"));
  p.setFont(QFont("Segoe UI", 10, QFont::DemiBold));
  p.drawText(notesRect.adjusted(16, 12, -16, -notesRect.height() + 34), Qt::AlignLeft, tr("TỌA ĐỘ & GHI CHÚ KHU ĐẤT", "SITE COORDINATES & NOTES"));
  p.setPen(QColor("#4a4844"));
  p.setFont(QFont("Segoe UI", 9.5));
  QString body = QString("WGS84: %1, %2  ·  R = %3 m\n").arg(project.site.lat, 0, 'f', 5).arg(project.site.lon, 0, 'f', 5).arg(qRound(project.site.radius));
  if (plot && massing && plot->active && massing->enabled) {
   const auto mm = evaluateMassing(*plot, *massing);
   if (mm.valid) {
    body += QString(tr("Khối đề xuất: BCR %1% · FAR %2 · GFA %3 m² · Cao %4 m (%5 tầng)\n",
                       "Proposed Massing: BCR %1% · FAR %2 · GFA %3 m² · H %4 m (%5 fl)\n"))
     .arg(loc.toString(mm.bcrPercent, 'f', 1)).arg(loc.toString(mm.far, 'f', 2))
     .arg(loc.toString(mm.totalGfaM2, 'f', 0)).arg(loc.toString(mm.totalHeightM, 'f', 1)).arg(mm.totalFloors);
   }
  }
  body += (project.notes.trimmed().isEmpty() ? tr("Dữ liệu hiện trạng mở dùng cho giai đoạn nghiên cứu phương án kiến trúc.", "Open-data baseline prepared for architectural site analysis.") : project.notes.trimmed());
  p.drawText(notesRect.adjusted(16, 40, -16, -12), Qt::TextWordWrap, body);
 }
 drawFooter();

 // ── PAGE 2: 2×2 Architectural Analytical Diagrams Matrix ──
 writer.newPage();
 drawHeader(tr("02 / BỘ DIAGRAM PHÂN TÍCH ĐÔ THỊ", "02 / ARCHITECTURAL DIAGRAM MATRIX"), project.site.name, 2);
 const QVector<QPair<QString, QString>> diagPanels = {
  {"figure", tr("A. ĐẶC – RỖNG (FIGURE–GROUND)", "A. FIGURE–GROUND")},
  {"height", tr("B. CHIỀU CAO CÔNG TRÌNH", "B. BUILDING HEIGHTS")},
  {"roads",  tr("C. MẠNG LƯỚI GIAO THÔNG", "C. MOBILITY NETWORK")},
  {"green",  tr("D. MẢNG XANH & MẶT NƯỚC", "D. GREEN & WATER")},
 };
 const double cellW = (W - 150) * 0.5;
 const double cellH = (H - 220) * 0.5;
 for (int i = 0; i < 4; ++i) {
  const double rx = 60 + (i % 2) * (cellW + 30);
  const double ry = 132 + (i / 2) * (cellH + 24);
  p.setPen(QColor("#1a1918"));
  p.setFont(QFont("Segoe UI", 10, QFont::DemiBold));
  p.drawText(QRectF(rx, ry, cellW, 20), Qt::AlignLeft, diagPanels[i].second);
  const auto tLayers = thematicLayers(layers, diagPanels[i].first);
  drawPlanInRect(p, project, tLayers, palette, diagPanels[i].first, QRectF(rx, ry + 24, cellW, cellH - 24));
 }
 drawFooter();

 // ── PAGE 3: Architectural Section A–A' + Climate Station Summary ──
 writer.newPage();
 drawHeader(tr("03 / MẶT CẮT KIẾN TRÚC A–A' & KHÍ HẬU", "03 / ARCHITECTURAL SECTION A–A' & CLIMATE"), project.site.name, 3);
 TerrainGrid dem;
 for (const auto &f : environmentFields(envDir, project.site)) {
  if (f["id"].toString() == "gedtm30") { dem = TerrainGrid::fromEnvironmentField(f); break; }
 }
 const double r = std::max(80.0, project.site.radius * 0.92);
 const auto sec = computeSection(project, {-r, 0}, {r, 0}, SectionMode::FlatUrban, dem.valid ? &dem : nullptr, 120.0, plot, massing);

 const QRectF secBox(60, 134, W - 120, H * 0.48);
 p.setPen(QPen(QColor("#e3e0d9"), 1));
 p.setBrush(Qt::white);
 p.drawRoundedRect(secBox, 10, 10);
 if (sec.length > 1.0) {
  const QRectF sp = secBox.adjusted(64, 34, -36, -64);
  const double sxScale = sp.width() / sec.length;
  const double spanY = std::max(28.0, (sec.maxTop - sec.minGround) + 18.0);
  const double syScale = (sp.height() * 0.72) / spanY;
  const double baseY = sp.bottom() - 28.0;
  auto sx = [&](double s) { return sp.left() + s * sxScale; };
  auto sy = [&](double e) { return baseY - (e - sec.minGround) * syScale; };

  p.save();
  p.setClipRect(sp);
  for (const auto &bg : sec.skyline) {
   p.setPen(Qt::NoPen);
   p.setBrush(QColor(218, 215, 208, 90));
   p.drawRect(QRectF(sx(bg.s0), sy(bg.groundElev + bg.height), std::max(1.5, sx(bg.s1) - sx(bg.s0)), std::max(1.0, sy(bg.groundElev) - sy(bg.groundElev + bg.height))));
  }
  for (const auto &b : sec.buildings) {
   const bool isProp = (b.kind == "proposed");
   p.setBrush(isProp ? QColor("#d2643c") : QColor("#eae7e1"));
   p.setPen(QPen(isProp ? QColor("#7c2d12") : QColor("#232220"), isProp ? 1.6 : 1.3));
   const double yTop = sy(b.groundElev + b.baseOffset + b.height);
   const double yBot = sy(b.groundElev + b.baseOffset);
   p.drawRect(QRectF(sx(b.s0), yTop, std::max(2.0, sx(b.s1) - sx(b.s0)), std::max(2.0, yBot - yTop)));
  }
  p.setPen(Qt::NoPen);
  p.setBrush(QColor("#474644"));
  p.drawRect(QRectF(sp.left(), baseY, sp.width(), 24));
  for (const auto &w : sec.waters) {
   p.setBrush(QColor("#92c4d6"));
   p.drawRect(QRectF(sx(w.s0), baseY, std::max(2.0, sx(w.s1) - sx(w.s0)), 10));
  }
  p.restore();
  p.setPen(QColor("#4a4844"));
  p.setFont(QFont("Segoe UI", 9, QFont::DemiBold));
  p.drawText(QRectF(sp.left(), sp.bottom() + 6, 40, 18), Qt::AlignLeft, "A");
  p.drawText(QRectF(sp.right() - 120, sp.bottom() + 6, 120, 18), Qt::AlignRight, QString("%1 m  A'").arg(qRound(sec.length)));
 }

 // Bottom climate summary card
 const auto station = nearestClimate(climateFile, project.site);
 const QRectF climBox(60, secBox.bottom() + 24, W - 120, H - secBox.bottom() - 88);
 p.setPen(QPen(QColor("#e3e0d9"), 1));
 p.setBrush(Qt::white);
 p.drawRoundedRect(climBox, 10, 10);
 p.setPen(QColor("#1a1918"));
 p.setFont(QFont("Segoe UI", 11, QFont::DemiBold));
 if (!station.isEmpty()) {
  const auto clim = station["climate"].toObject();
  const auto months = clim["monthly"].toArray();
  p.drawText(climBox.adjusted(20, 14, -20, -climBox.height() + 40), Qt::AlignLeft,
             tr("TRẠM KHÍ HẬU TMY GẦN NHẤT: ", "NEAREST TMY CLIMATE STATION: ") + station["station"].toString()
             + QString(" (%1 km · %2)").arg(station["distance_km"].toDouble(), 0, 'f', 1).arg(clim["period"].toString()));
  // Draw compact 12-month temperature + wind summary bars
  const double gx = climBox.left() + 36, gw = climBox.width() - 72, gy = climBox.bottom() - 36, gh = std::max(50.0, climBox.height() - 96);
  const double mSlot = gw / 12.0;
  for (int m = 0; m < 12 && m < months.size(); ++m) {
   const double tVal = months[m].toObject()["temperature"].toDouble(24.0);
   const double bh = std::clamp((tVal / 40.0) * gh, 8.0, gh);
   p.setPen(Qt::NoPen);
   p.setBrush(QColor("#c47a56"));
   p.drawRoundedRect(QRectF(gx + m * mSlot + 10, gy - bh, mSlot - 20, bh), 3, 3);
   p.setPen(QColor("#5f5c57"));
   p.setFont(QFont("Segoe UI", 8.5));
   p.drawText(QRectF(gx + m * mSlot, gy + 5, mSlot, 18), Qt::AlignCenter, QString("T%1").arg(m + 1));
   p.drawText(QRectF(gx + m * mSlot, gy - bh - 18, mSlot, 16), Qt::AlignCenter, QString::number(tVal, 'f', 1) + "°");
  }
 } else {
  p.drawText(climBox.adjusted(20, 18, -20, -18), Qt::AlignVCenter,
             tr("Chưa có trạm khí hậu TMY đi kèm trong phạm vi 100 km quanh khu đất này.", "No bundled TMY climate station within 100 km of this site."));
 }
 drawFooter();

 p.end();
 return out.commit();
}

} // namespace ga
