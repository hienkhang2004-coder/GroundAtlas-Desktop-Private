#include "exporter.h"
#include "sitegeometry.h"
#include "earcut.hpp"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineF>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QTextStream>
#include <QUuid>
#include <QtEndian>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <vector>

namespace ga {
namespace {

DccAppInfo findLatestApp(const QString &rootDir, const QRegularExpression &pattern, const QString &relExe) {
 QDir dir(rootDir);
 if (!dir.exists()) return {};
 auto entries = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
 std::sort(entries.begin(), entries.end(), [](const QString &a, const QString &b) { return a > b; });
 for (const auto &name : entries) {
  if (!pattern.match(name).hasMatch()) continue;
  const QString full = dir.filePath(name + "/" + relExe);
  if (QFileInfo::exists(full)) return {name, QDir::toNativeSeparators(full)};
 }
 return {};
}

QString xmlEsc(QString s) {
 s.replace('&', "&amp;").replace('<', "&lt;").replace('>', "&gt;").replace('"', "&quot;");
 return s;
}

uint32_t expSpatialHash(double x, double y, uint32_t salt = 0) {
 const uint32_t hx = uint32_t(std::abs(int(qRound(x * 13.0)))) * 73856093u;
 const uint32_t hy = uint32_t(std::abs(int(qRound(y * 17.0)))) * 19349663u;
 uint32_t h = hx ^ hy ^ (salt * 83492791u);
 h ^= (h >> 16);
 h *= 0x7feb352du;
 h ^= (h >> 15);
 return h;
}

QPolygonF cleanRing2D(const QPolygonF &ring) {
 QPolygonF out;
 out.reserve(ring.size());
 for (const auto &pt : ring) {
  if (!std::isfinite(pt.x()) || !std::isfinite(pt.y())) continue;
  if (!out.isEmpty() && QLineF(out.last(), pt).length() < 0.03) continue;
  out.append(pt);
 }
 while (out.size() >= 2 && QLineF(out.first(), out.last()).length() < 0.03) out.removeLast();
 return out;
}

bool segsIntersect2D(const QPointF &a, const QPointF &b, const QPointF &c, const QPointF &d) {
 auto cr = [](const QPointF &u, const QPointF &v, const QPointF &w) {
  return (v.x() - u.x()) * (w.y() - u.y()) - (v.y() - u.y()) * (w.x() - u.x());
 };
 const double d1 = cr(a, b, c), d2 = cr(a, b, d);
 const double d3 = cr(c, d, a), d4 = cr(c, d, b);
 return (((d1 > 1e-6 && d2 < -1e-6) || (d1 < -1e-6 && d2 > 1e-6)) &&
         ((d3 > 1e-6 && d4 < -1e-6) || (d3 < -1e-6 && d4 > 1e-6)));
}

QPolygonF removeCollinear2D(const QPolygonF &ring) {
 QPolygonF src = cleanRing2D(ring);
 if (src.size() <= 3) return src;
 QPolygonF out;
 out.reserve(src.size());
 const int n = src.size();
 for (int i = 0; i < n; ++i) {
  const QPointF e1 = src[i] - src[(i + n - 1) % n];
  const QPointF e2 = src[(i + 1) % n] - src[i];
  const double l1 = std::hypot(e1.x(), e1.y()), l2 = std::hypot(e2.x(), e2.y());
  if (l1 < 0.08 || l2 < 0.08) continue;
  if ((e1.x() * e2.x() + e1.y() * e2.y()) / (l1 * l2) > 0.9985) continue;
  out.append(src[i]);
 }
 return out.size() >= 3 ? out : src;
}

QPolygonF safeParapetInset2D(const QPolygonF &ccwOuter, double insetM) {
 const int n = ccwOuter.size();
 if (n < 3 || n > 40 || insetM <= 0.05) return {};
 const double outerArea = ringArea(ccwOuter);
 if (outerArea < 36.0) return {};
 QPolygonF inner;
 inner.reserve(n);
 for (int i = 0; i < n; ++i) {
  const QPointF prev = ccwOuter[(i + n - 1) % n], curr = ccwOuter[i], next = ccwOuter[(i + 1) % n];
  const QPointF e1 = curr - prev, e2 = next - curr;
  const double l1 = std::hypot(e1.x(), e1.y()), l2 = std::hypot(e2.x(), e2.y());
  if (l1 < 0.15 || l2 < 0.15) return {};
  const QPointF n1(-e1.y() / l1, e1.x() / l1), n2(-e2.y() / l2, e2.x() / l2);
  QPointF bis = n1 + n2;
  const double bLen = std::hypot(bis.x(), bis.y());
  if (bLen < 1e-4) {
   inner.append(curr + n1 * insetM);
  } else {
   bis /= bLen;
   const double denom = bis.x() * n1.x() + bis.y() * n1.y();
   if (denom < 0.30) return {};
   inner.append(curr + bis * std::min(insetM / denom, insetM * 2.0));
  }
 }
 const double innerArea = ringArea(inner);
 if (innerArea <= outerArea * 0.22 || innerArea >= outerArea * 0.96) return {};
 for (int i = 0; i < n; ++i) {
  if (!ccwOuter.containsPoint(inner[i], Qt::OddEvenFill)) return {};
  const QPointF oe = ccwOuter[(i + 1) % n] - ccwOuter[i];
  const QPointF ie = inner[(i + 1) % n] - inner[i];
  if (std::hypot(ie.x(), ie.y()) < 0.25) return {};
  if (oe.x() * ie.x() + oe.y() * ie.y() <= 0.0) return {};
 }
 for (int i = 0; i < n; ++i) {
  for (int j = i + 2; j < n; ++j) {
   if (i == 0 && j == n - 1) continue;
   if (segsIntersect2D(inner[i], inner[(i + 1) % n], inner[j], inner[(j + 1) % n])) return {};
  }
 }
 return inner;
}

QPolygonF safeMicroInset2D(const QPolygonF &ring, double insetM = 0.015) {
 QPolygonF clean = cleanRing2D(ring);
 const int n = clean.size();
 if (n < 3 || n > 64 || insetM <= 1e-4) return ring;
 const double signedA = ringArea(clean), absA = std::abs(signedA);
 if (absA < 10.0) return ring;
 const bool ccw = (signedA > 0.0);
 QPolygonF work = clean;
 if (!ccw) std::reverse(work.begin(), work.end());
 QPolygonF out;
 out.reserve(n);
 for (int i = 0; i < n; ++i) {
  const QPointF prev = work[(i + n - 1) % n], curr = work[i], next = work[(i + 1) % n];
  const QPointF e1 = curr - prev, e2 = next - curr;
  const double l1 = std::hypot(e1.x(), e1.y()), l2 = std::hypot(e2.x(), e2.y());
  if (l1 < 0.06 || l2 < 0.06) return ring;
  const QPointF n1(-e1.y() / l1, e1.x() / l1), n2(-e2.y() / l2, e2.x() / l2);
  QPointF bis = n1 + n2;
  const double bLen = std::hypot(bis.x(), bis.y());
  if (bLen < 1e-4) out.append(curr + n1 * insetM);
  else {
   bis /= bLen;
   const double denom = std::max(0.40, bis.x() * n1.x() + bis.y() * n1.y());
   out.append(curr + bis * std::min(insetM / denom, insetM * 2.0));
  }
 }
 const double newA = ringArea(out);
 if (newA <= absA * 0.70 || newA >= absA * 0.9995) return ring;
 for (int i = 0; i < n; ++i) {
  const QPointF oe = work[(i + 1) % n] - work[i];
  const QPointF ie = out[(i + 1) % n] - out[i];
  if (oe.x() * ie.x() + oe.y() * ie.y() <= 0.0) return ring;
 }
 if (!ccw) std::reverse(out.begin(), out.end());
 return out;
}

struct CleanPoly2D { QVector<QPolygonF> rings; };

QVector<CleanPoly2D> painterPathToPolys(const QPainterPath &path, double simplifyTolM = 0.16) {
 const auto rawPolys = path.toSubpathPolygons();
 QVector<QPolygonF> cleaned;
 QVector<double> absAreas;
 cleaned.reserve(rawPolys.size());
 absAreas.reserve(rawPolys.size());
 for (const auto &rp : rawPolys) {
  QPolygonF r = cleanRing2D(rp);
  if (r.size() > 6 && simplifyTolM > 0.01) {
   QPolygonF closed = r;
   closed.append(r.first());
   QPolygonF simp = simplifyPolyline(closed, simplifyTolM);
   if (simp.size() >= 4 && QLineF(simp.first(), simp.last()).length() < 0.05) simp.removeLast();
   r = cleanRing2D(simp);
  }
  if (r.size() < 3) continue;
  const double aa = std::abs(ringArea(r));
  if (aa < 0.25) continue;
  cleaned.append(std::move(r));
  absAreas.append(aa);
 }
 const int n = cleaned.size();
 QVector<int> depth(n, 0), parent(n, -1);
 QVector<QRectF> bboxes(n);
 for (int i = 0; i < n; ++i) bboxes[i] = cleaned[i].boundingRect();
 for (int i = 0; i < n; ++i) {
  double bestParentArea = 1e30;
  for (int j = 0; j < n; ++j) {
   if (i == j || absAreas[j] <= absAreas[i]) continue;
   if (!bboxes[j].contains(cleaned[i][0])) continue;
   if (cleaned[j].containsPoint(cleaned[i][0], Qt::OddEvenFill)) {
    ++depth[i];
    if (absAreas[j] < bestParentArea) { bestParentArea = absAreas[j]; parent[i] = j; }
   }
  }
 }
 QVector<CleanPoly2D> out;
 QHash<int, int> outIndex;
 for (int i = 0; i < n; ++i) {
  if (depth[i] % 2 == 0) { outIndex.insert(i, out.size()); out.append({{cleaned[i]}}); }
 }
 for (int i = 0; i < n; ++i) {
  if (depth[i] % 2 == 1 && parent[i] >= 0 && outIndex.contains(parent[i])) {
   out[outIndex.value(parent[i])].rings.append(cleaned[i]);
  }
 }
 return out;
}

void strokeRoadToPath(QPainterPath &accum, const QPolygonF &polyline, double widthM) {
 if (polyline.size() < 2 || widthM <= 0.1) return;
 QPainterPath center;
 center.moveTo(polyline[0]);
 for (int i = 1; i < polyline.size(); ++i) center.lineTo(polyline[i]);
 if (polyline.first() == polyline.last() && polyline.size() > 2) center.closeSubpath();
 QPainterPathStroker stroker;
 stroker.setWidth(widthM);
 stroker.setCapStyle(Qt::RoundCap);
 stroker.setJoinStyle(Qt::RoundJoin);
 stroker.setCurveThreshold(0.45);
 accum.addPath(stroker.createStroke(center));
}

struct ContourSeg { QPointF a, b; double elev; };

QVector<ContourSeg> extractDemContourSegments(const Project &project, const TerrainGrid *dem, int gridN = 44) {
 QVector<ContourSeg> out;
 if (!dem || !dem->valid || dem->maxVal <= dem->minVal + 0.5) return out;
 const QPolygonF boundary = project.site.boundary.isEmpty() ? primitiveBoundary(project.site) : project.site.boundary;
 const QRectF b = boundary.boundingRect();
 if (b.width() < 5.0 || b.height() < 5.0) return out;
 const double dx = b.width() / gridN, dy = b.height() / gridN;
 QVector<double> grid((gridN + 1) * (gridN + 1), 0.0);
 double minV = 1e9, maxV = -1e9;
 for (int gy = 0; gy <= gridN; ++gy) {
  for (int gx = 0; gx <= gridN; ++gx) {
   const QPointF pt(b.left() + gx * dx, b.top() + gy * dy);
   const QPointF ll = geographicPoint(pt, project.site);
   const double v = dem->sample(ll.x(), ll.y(), dem->minVal);
   grid[gy * (gridN + 1) + gx] = v;
   if (boundary.containsPoint(pt, Qt::OddEvenFill) && std::isfinite(v)) {
    minV = std::min(minV, v);
    maxV = std::max(maxV, v);
   }
  }
 }
 const double span = maxV - minV;
 if (!std::isfinite(span) || span < 1.0) return out;
 const double step = (span > 45.0) ? 5.0 : ((span > 18.0) ? 2.0 : 1.0);
 const double zStart = std::ceil(minV / step) * step;
 for (double lv = zStart; lv <= maxV; lv += step) {
  for (int gy = 0; gy < gridN; ++gy) {
   for (int gx = 0; gx < gridN; ++gx) {
    const QPointF p00(b.left() + gx * dx, b.top() + gy * dy);
    const QPointF p10(b.left() + (gx + 1) * dx, b.top() + gy * dy);
    const QPointF p11(b.left() + (gx + 1) * dx, b.top() + (gy + 1) * dy);
    const QPointF p01(b.left() + gx * dx, b.top() + (gy + 1) * dy);
    if (!boundary.containsPoint((p00 + p11) * 0.5, Qt::OddEvenFill)) continue;
    const double v[4] = {
     grid[gy * (gridN + 1) + gx], grid[gy * (gridN + 1) + gx + 1],
     grid[(gy + 1) * (gridN + 1) + gx + 1], grid[(gy + 1) * (gridN + 1) + gx]
    };
    const QPointF c[4] = {p00, p10, p11, p01};
    QPointF hits[4];
    int hc = 0;
    for (int e = 0; e < 4; ++e) {
     const int e2 = (e + 1) & 3;
     if ((v[e] <= lv && v[e2] > lv) || (v[e2] <= lv && v[e] > lv)) {
      const double t = (lv - v[e]) / (v[e2] - v[e]);
      if (hc < 4) hits[hc++] = c[e] + (c[e2] - c[e]) * std::clamp(t, 0.0, 1.0);
     }
    }
    if (hc >= 2) out.append({hits[0], hits[1], lv});
    if (hc == 4) out.append({hits[2], hits[3], lv});
   }
  }
 }
 return out;
}

// ============================================================================
// Shared Architectural Site Classification & Boolean Pre-processing
// Powers Studio-Pro DXF, Layered SVG, PBR GLB, Blender .BLEND, COLLADA .DAE, OBJ+MTL & 3D-Print STL!
// ============================================================================
struct SiteExportContext {
 QPolygonF boundary;
 QPainterPath boundaryPath;
 bool hasActivePlot = false;
 QPolygonF plotPoly;
 QRectF plotBounds;
 bool useDem = false;
 double demBase = 0.0;

 QPainterPath mergedRoads, mergedBridges, clippedWater, clippedGreen;
 QVector<CleanPoly2D> roadPolys, bridgePolys, waterPolys, blockPolys, greenPolysClean;
 QColor roadColor{"#d2cec6"}, waterColor{"#b9d2df"}, greenColor{"#c5d6b8"};

 struct BldItem {
  QVector<QPolygonF> rings;
  QRectF bounds;
  QPointF cen;
  double height = 0.0;
  bool estimated = false;
  bool insidePlot = false;
  QColor color;
  QString name;
 };
 QVector<BldItem> buildings;

 struct RoadSeg { QPointF a, b; double widthM; bool driveable; bool isBridge; };
 QVector<RoadSeg> roadSegments;
 struct RoadCenterline { QPolygonF polyline; double widthM; bool isBridge; QString name; int priority; };
 QVector<RoadCenterline> roadLines;
 struct StreetLabel { QPointF pos; double angleDeg; QString text; double segLen; };
 QVector<StreetLabel> streetLabels;
 QVector<QPointF> treePoints;
 QVector<QPointF> plazaPoints;
 struct GreenFeature { QVector<QPolygonF> rings; QRectF bounds; QColor color; };
 QVector<GreenFeature> rawGreens;

 double terrainZ(const Project &project, const TerrainGrid *dem, const QPointF &pt) const {
  if (!useDem || !dem) return 0.0;
  const QPointF ll = geographicPoint(pt, project.site);
  const double v = dem->sample(ll.x(), ll.y(), demBase);
  return std::isfinite(v) ? std::max(0.0, (v - demBase) * 1.35) : 0.0;
 }

 bool hitsBuilding(const QPointF &pt, double pad = 0.65) const {
  const QPointF offs[5] = {{0, 0}, {pad, 0}, {-pad, 0}, {0, pad}, {0, -pad}};
  for (const auto &b : buildings) {
   if (!b.bounds.adjusted(-pad - 0.1, -pad - 0.1, pad + 0.1, pad + 0.1).contains(pt)) continue;
   for (const auto &o : offs) {
    if (b.rings[0].containsPoint(pt + o, Qt::OddEvenFill)) return true;
   }
  }
  return false;
 }
};

SiteExportContext analyzeSiteForExport(const Project &project,
                                       const QVector<Layer> &layers,
                                       const Palette &palette,
                                       const QString &diagram,
                                       const PlotDesign *plot,
                                       const TerrainGrid *dem) {
 SiteExportContext ctx;
 ctx.boundary = project.site.boundary.isEmpty() ? primitiveBoundary(project.site) : project.site.boundary;
 ctx.boundaryPath.setFillRule(Qt::WindingFill);
 if (ctx.boundary.size() >= 3) {
  ctx.boundaryPath.addPolygon(ctx.boundary);
  ctx.boundaryPath.closeSubpath();
 }
 ctx.hasActivePlot = (plot && plot->active && plot->polygon().size() >= 3);
 if (ctx.hasActivePlot) {
  ctx.plotPoly = plot->polygon();
  ctx.plotBounds = ctx.plotPoly.boundingRect();
 }
 ctx.useDem = (dem && dem->valid);
 if (ctx.useDem) {
  ctx.demBase = 1e9;
  for (const auto &v : dem->values) if (std::isfinite(v)) ctx.demBase = std::min(ctx.demBase, double(v));
  if (!std::isfinite(ctx.demBase) || ctx.demBase > 1e8) ctx.demBase = 0.0;
 }

 auto cleanLayers = layers;
 for (auto &l : cleanLayers) l.presentation.remove("shadow");

 QPainterPath roadsAccum, bridgesAccum, waterAccum, greenAccum;
 roadsAccum.setFillRule(Qt::WindingFill);
 bridgesAccum.setFillRule(Qt::WindingFill);
 waterAccum.setFillRule(Qt::OddEvenFill);
 greenAccum.setFillRule(Qt::WindingFill);

 bool sawRoadCol = false, sawWaterCol = false, sawGreenCol = false;
 double maxRwSeen = 0.0;
 ctx.waterColor = palette.water.isValid() ? palette.water : QColor("#b9d2df");
 if (ctx.waterColor.alpha() > 225) ctx.waterColor.setAlpha(215);
 ctx.greenColor = palette.green.isValid() ? palette.green : QColor("#c5d6b8");

 QHash<QString, SiteExportContext::StreetLabel> bestStreetLabels;

 for (int idx = 0; idx < project.features.size(); ++idx) {
  const auto &f = project.features[idx];
  const auto paints = featurePaints(f, cleanLayers, diagram);
  if (paints.isEmpty() || f.rings.isEmpty()) continue;
  const auto &top = paints.last();
  const QColor color = compositePaints(paints);
  const QPointF cen = f.bounds().center();

  if (top.kind == Geometry::Polygon) {
   if (matchesLayer(f, "buildings")) {
    const uint32_t bh = expSpatialHash(cen.x(), cen.y(), uint32_t(idx + 17));
    double h = f.knownHeight() ? f.height : 0.0;
    bool est = false;
    if (h < 1.2) {
     const double a = f.area();
     const double baseEst = (a < 55.0) ? 6.8 : ((a < 140.0) ? 10.2 : ((a < 320.0) ? 13.6 : 17.0));
     h = std::max(3.6, baseEst + (double(bh % 9u) - 4.0) * 0.12);
     est = true;
    } else {
     h += (double(bh % 7u) - 3.0) * 0.005;
    }
    const bool inPlot = ctx.hasActivePlot && ctx.plotBounds.contains(cen) && ctx.plotPoly.containsPoint(cen, Qt::OddEvenFill);
    ctx.buildings.append({f.rings, f.bounds(), cen, h, est, inPlot, color, f.tags["name"].toString().trimmed()});
   } else if (matchesLayer(f, "water")) {
    if (!sawWaterCol) {
     QColor wc = color;
     if (wc.alpha() > 225) wc.setAlpha(215);
     ctx.waterColor = wc;
     sawWaterCol = true;
    }
    QPainterPath fw;
    fw.setFillRule(Qt::OddEvenFill);
    bool added = false;
    for (const auto &r : f.rings) {
     const QPolygonF cr = cleanRing2D(r);
     if (cr.size() >= 3) { fw.addPolygon(cr); fw.closeSubpath(); added = true; }
    }
    if (added) waterAccum = waterAccum.isEmpty() ? fw : waterAccum.united(fw);
   } else if (matchesLayer(f, "green") || matchesLayer(f, "parks")) {
    if (!sawGreenCol) { ctx.greenColor = color; sawGreenCol = true; }
    QPolygonF cr = cleanRing2D(f.rings[0]);
    if (cr.size() >= 3) {
     if (ringArea(cr) < 0.0) std::reverse(cr.begin(), cr.end());
     greenAccum.addPolygon(cr);
     greenAccum.closeSubpath();
    }
    if (f.area() > 140.0) {
     ctx.rawGreens.append({f.rings, f.bounds(), color});
     if (f.area() > 250.0) ctx.plazaPoints.append(cen);
    }
   }
  } else if (top.kind == Geometry::Line) {
   if (f.tags["natural"].toString() == "tree_row") {
    const auto &pl = f.rings[0];
    for (int i = 0; i + 1 < pl.size(); ++i) {
     const int n = std::max(1, int(QLineF(pl[i], pl[i + 1]).length() / 9.0));
     for (int k = 0; k < n; ++k) ctx.treePoints.append(pl[i] + (pl[i + 1] - pl[i]) * (double(k) / n));
    }
   } else {
    const double rw = lineWidthMetres(f, top.layer, project.site.radius);
    const QString hw = f.tags["highway"].toString();
    const QString br = f.tags["bridge"].toString().toLower();
    const bool isBridge = (!br.isEmpty() && br != "no" && br != "false");
    const bool isFootOnly = (hw == "footway" || hw == "path" || hw == "steps" || hw == "pedestrian" || hw == "cycleway");
    int prio = 0;
    if (hw == "trunk" || hw == "primary" || hw == "motorway") prio = 4;
    else if (hw == "secondary" || hw == "primary_link") prio = 3;
    else if (hw == "tertiary" || hw == "secondary_link" || rw >= 7.5) prio = 2;
    else if (hw == "residential" || hw == "unclassified" || hw == "road" || rw >= 5.5) prio = 1;

    if (rw >= 1.2) {
     if (isBridge && rw >= 2.2) strokeRoadToPath(bridgesAccum, f.rings[0], rw + 0.8);
     else strokeRoadToPath(roadsAccum, f.rings[0], rw);
     if (!sawRoadCol || rw > maxRwSeen) {
      QColor rc = color;
      if (rc.lightness() > 236 && palette.paper.lightness() > 220) rc = QColor("#d5d2ca");
      ctx.roadColor = rc;
      maxRwSeen = rw;
      sawRoadCol = true;
     }
    }
    const QString stName = f.tags["name"].toString().trimmed();
    ctx.roadLines.append({f.rings[0], rw, isBridge, stName, prio});
    const bool driveable = (!isFootOnly && (prio >= 2 || rw >= 7.5) && rw >= 4.2);
    const auto &pl = f.rings[0];
    for (int i = 0; i + 1 < pl.size(); ++i) {
     const double segL = QLineF(pl[i], pl[i + 1]).length();
     if (rw >= 2.6 && segL >= 18.0) ctx.roadSegments.append({pl[i], pl[i + 1], rw, driveable, isBridge});
     if (!stName.isEmpty() && prio >= 1 && segL >= 28.0) {
      const QPointF mid = (pl[i] + pl[i + 1]) * 0.5;
      if (ctx.boundaryPath.isEmpty() || ctx.boundaryPath.contains(mid)) {
       double ang = std::atan2(pl[i + 1].y() - pl[i].y(), pl[i + 1].x() - pl[i].x()) * 180.0 / M_PI;
       if (ang > 90.0) ang -= 180.0;
       if (ang < -90.0) ang += 180.0;
       if (!bestStreetLabels.contains(stName) || segL > bestStreetLabels[stName].segLen) {
        bestStreetLabels[stName] = {mid, ang, stName, segL};
       }
      }
     }
    }
   }
  } else if (matchesLayer(f, "trees") || f.tags["natural"].toString() == "tree") {
   ctx.treePoints.append(f.rings[0][0]);
  }
 }

 for (auto it = bestStreetLabels.constBegin(); it != bestStreetLabels.constEnd(); ++it) {
  ctx.streetLabels.append(it.value());
 }
 std::sort(ctx.streetLabels.begin(), ctx.streetLabels.end(),
           [](const auto &a, const auto &b) { return a.segLen > b.segLen; });
 if (ctx.streetLabels.size() > 36) ctx.streetLabels.resize(36);

 if (!roadsAccum.isEmpty()) {
  ctx.mergedRoads = roadsAccum.simplified();
  if (!ctx.boundaryPath.isEmpty()) ctx.mergedRoads = ctx.mergedRoads.intersected(ctx.boundaryPath);
 }
 if (!bridgesAccum.isEmpty()) {
  ctx.mergedBridges = bridgesAccum.simplified();
  if (!ctx.boundaryPath.isEmpty()) ctx.mergedBridges = ctx.mergedBridges.intersected(ctx.boundaryPath);
 }
 if (!waterAccum.isEmpty()) {
  ctx.clippedWater = ctx.boundaryPath.isEmpty() ? waterAccum : waterAccum.intersected(ctx.boundaryPath);
 }

 ctx.roadPolys = painterPathToPolys(ctx.mergedRoads, 0.16);
 ctx.bridgePolys = painterPathToPolys(ctx.mergedBridges, 0.16);
 ctx.waterPolys = painterPathToPolys(ctx.clippedWater, 0.18);

 QPainterPath blocksPath = ctx.boundaryPath;
 if (!blocksPath.isEmpty()) {
  if (!ctx.mergedRoads.isEmpty()) blocksPath = blocksPath.subtracted(ctx.mergedRoads);
  if (!ctx.clippedWater.isEmpty()) blocksPath = blocksPath.subtracted(ctx.clippedWater);
  ctx.blockPolys = painterPathToPolys(blocksPath, 0.16);
 }

 if (!greenAccum.isEmpty()) {
  // Intersect parks with already-clean land blocks (avoids Qt QPathClipper BoolSub parity inversion!)
  QPainterPath safeBlocks = blocksPath;
  if (!ctx.mergedBridges.isEmpty() && !safeBlocks.isEmpty()) safeBlocks = safeBlocks.subtracted(ctx.mergedBridges);
  ctx.clippedGreen = greenAccum.simplified();
  ctx.clippedGreen.setFillRule(Qt::OddEvenFill);
  if (!safeBlocks.isEmpty()) ctx.clippedGreen = ctx.clippedGreen.intersected(safeBlocks);
  else if (!ctx.boundaryPath.isEmpty()) ctx.clippedGreen = ctx.clippedGreen.intersected(ctx.boundaryPath);

  const auto rawPolys = painterPathToPolys(ctx.clippedGreen, 0.18);
  for (const auto &gp : rawPolys) {
   // Verify a strictly interior point lies inside original greenAccum (100% guards against clipper inversion)
   std::vector<std::vector<std::array<double, 2>>> ec;
   QVector<QPointF> flat;
   for (const auto &r : gp.rings) {
    if (r.size() < 3) continue;
    std::vector<std::array<double, 2>> rr;
    rr.reserve(r.size());
    for (const auto &p : r) { rr.push_back({p.x(), p.y()}); flat.append(p); }
    ec.push_back(std::move(rr));
   }
   bool verifiedInside = false;
   if (!ec.empty()) {
    const auto idx = mapbox::earcut<uint32_t>(ec);
    for (size_t k = 0; k + 2 < idx.size(); k += 3) {
     const QPointF &a = flat[int(idx[k])], &b = flat[int(idx[k + 1])], &c = flat[int(idx[k + 2])];
     const double ta = std::abs((b.x() - a.x()) * (c.y() - a.y()) - (c.x() - a.x()) * (b.y() - a.y()));
     if (ta < 0.05) continue;
     const QPointF mid = (a + b + c) / 3.0;
     verifiedInside = greenAccum.contains(mid);
     break;
    }
   }
   if (verifiedInside) ctx.greenPolysClean.append(gp);
  }
 }

 // Scatter park & street avenue trees when explicit OSM trees are sparse
 if (ctx.treePoints.size() < 25 && !ctx.rawGreens.isEmpty()) {
  constexpr double kStep = 18.0;
  for (const auto &gp : ctx.rawGreens) {
   if (ctx.treePoints.size() >= 180) break;
   const QRectF b = gp.bounds;
   for (double y = std::floor(b.top() / kStep) * kStep + 9.0; y <= b.bottom() && ctx.treePoints.size() < 180; y += kStep) {
    for (double x = std::floor(b.left() / kStep) * kStep + 9.0; x <= b.right() && ctx.treePoints.size() < 180; x += kStep) {
     const uint32_t h = expSpatialHash(x, y, 53u);
     const QPointF pt(x + (double(h % 100u) / 100.0 - 0.5) * 6.5, y + (double((h >> 8) % 100u) / 100.0 - 0.5) * 6.5);
     if (!gp.rings[0].containsPoint(pt, Qt::OddEvenFill)) continue;
     if (!ctx.clippedWater.isEmpty() && ctx.clippedWater.contains(pt)) continue;
     if (!ctx.mergedRoads.isEmpty() && ctx.mergedRoads.contains(pt)) continue;
     if (ctx.hasActivePlot && ctx.plotPoly.containsPoint(pt, Qt::OddEvenFill)) continue;
     ctx.treePoints.append(pt);
    }
   }
  }
 }
 // Add avenue trees along major wide streets
 auto sortedRoads = ctx.roadLines;
 std::stable_sort(sortedRoads.begin(), sortedRoads.end(), [](const auto &a, const auto &b) { return a.priority > b.priority; });
 int streetAdded = 0;
 for (const auto &rl : sortedRoads) {
  if (rl.isBridge || rl.priority <= 0 || rl.widthM < 2.8) continue;
  if (ctx.treePoints.size() >= 280 || streetAdded >= 120) break;
  const auto &pl = rl.polyline;
  double acc = 9.0;
  for (int i = 0; i + 1 < pl.size() && ctx.treePoints.size() < 280 && streetAdded < 120; ++i) {
   const QPointF d = pl[i + 1] - pl[i];
   const double segL = std::hypot(d.x(), d.y());
   if (segL < 0.5) continue;
   const QPointF side(-d.y() / segL, d.x() / segL);
   const double lat = rl.widthM * 0.5 + 1.85;
   double cur = acc;
   while (cur <= segL && ctx.treePoints.size() < 280 && streetAdded < 120) {
    const QPointF bp = pl[i] + d * (cur / segL);
    for (double sgn : {1.0, -1.0}) {
     const QPointF cand = bp + side * (lat * sgn);
     if (!ctx.boundaryPath.isEmpty() && !ctx.boundaryPath.contains(cand)) continue;
     if (!ctx.mergedRoads.isEmpty() && ctx.mergedRoads.contains(cand)) continue;
     if (!ctx.mergedBridges.isEmpty() && ctx.mergedBridges.contains(cand)) continue;
     if (!ctx.clippedWater.isEmpty() && ctx.clippedWater.contains(cand)) continue;
     if (ctx.hasActivePlot && ctx.plotPoly.containsPoint(cand, Qt::OddEvenFill)) continue;
     if (ctx.hitsBuilding(cand, 0.75)) continue;
     bool close = false;
     for (const auto &tp : ctx.treePoints) {
      const double dx = tp.x() - cand.x(), dy = tp.y() - cand.y();
      if (dx * dx + dy * dy < 12.0 * 12.0) { close = true; break; }
     }
     if (!close) { ctx.treePoints.append(cand); ++streetAdded; }
    }
    cur += 17.5;
   }
   acc = cur - segL;
  }
 }
 return ctx;
}

// ============================================================================
// Shared Studio-Pro 3D Scene Builder (Named Semantic Nodes + True PBR Materials)
// Powers GLB, Blender .BLEND, COLLADA .DAE, Wavefront .OBJ+.MTL, and Watertight 3D-Print .STL!
// ============================================================================
struct StudioMat {
 QString name;
 QColor color;
 float metallic = 0.0f;
 float roughness = 0.84f;
};

struct StudioPrim {
 int matIdx = 0;
 QVector<Vertex> verts; // Triangles (size % 3 == 0)
};

struct StudioNode {
 QString name;
 QHash<int, int> matToPrim;
 QVector<StudioPrim> prims;
};

struct Studio3DScene {
 QVector<StudioMat> materials;
 QHash<QString, int> matMap;
 QVector<StudioNode> nodes;

 int getMat(const QString &name, const QColor &c, float metallic = 0.0f, float roughness = 0.84f) {
  const QColor safe = c.isValid() ? c : QColor("#dcd7ce");
  const QString key = QStringLiteral("%1_%2_%3_%4_%5").arg(name).arg(safe.red()).arg(safe.green()).arg(safe.blue()).arg(safe.alpha());
  if (matMap.contains(key)) return matMap.value(key);
  const int idx = materials.size();
  materials.append({QStringLiteral("%1_%2_%3_%4").arg(name).arg(safe.red()).arg(safe.green()).arg(safe.blue()), safe, metallic, roughness});
  matMap.insert(key, idx);
  return idx;
 }

 int addNode(const QString &name) {
  nodes.append(StudioNode{name, {}, {}});
  return nodes.size() - 1;
 }

 void pushTri(int nodeIdx, int matIdx, const QVector3D &a, const QVector3D &b, const QVector3D &c) {
  const QVector3D e1 = b - a, e2 = c - a;
  QVector3D n = QVector3D::crossProduct(e1, e2);
  if (n.lengthSquared() < 1e-10f) return;
  n.normalize();
  auto &node = nodes[nodeIdx];
  int pIdx = node.matToPrim.value(matIdx, -1);
  if (pIdx < 0) {
   pIdx = node.prims.size();
   node.matToPrim.insert(matIdx, pIdx);
   node.prims.append(StudioPrim{matIdx, {}});
  }
  const auto &col = materials[matIdx].color;
  const float r = float(col.redF()), g = float(col.greenF()), bl = float(col.blueF()), al = float(col.alphaF());
  auto &vs = node.prims[pIdx].verts;
  vs.append({a.x(), a.y(), a.z(), n.x(), n.y(), n.z(), r, g, bl, al, 0.0f});
  vs.append({b.x(), b.y(), b.z(), n.x(), n.y(), n.z(), r, g, bl, al, 0.0f});
  vs.append({c.x(), c.y(), c.z(), n.x(), n.y(), n.z(), r, g, bl, al, 0.0f});
 }

 void pushQuad(int nodeIdx, int matIdx, const QVector3D &a, const QVector3D &b, const QVector3D &c, const QVector3D &d) {
  pushTri(nodeIdx, matIdx, a, b, c);
  pushTri(nodeIdx, matIdx, a, c, d);
 }

 void addFlatPoly(int nodeIdx, int matIdx, const QVector<QPolygonF> &rings, double zM, bool upward) {
  if (rings.isEmpty()) return;
  using Pt = std::array<double, 2>;
  std::vector<std::vector<Pt>> poly;
  QVector<QPointF> allPts;
  for (int ri = 0; ri < rings.size(); ++ri) {
   QPolygonF cr = cleanRing2D(rings[ri]);
   if (cr.size() < 3) continue;
   if (ri == 0 && ringArea(cr) < 0.0) std::reverse(cr.begin(), cr.end());
   if (ri > 0 && ringArea(cr) > 0.0) std::reverse(cr.begin(), cr.end());
   std::vector<Pt> earRing;
   earRing.reserve(size_t(cr.size()));
   for (const auto &p : cr) { earRing.push_back({p.x(), p.y()}); allPts.append(p); }
   poly.push_back(std::move(earRing));
  }
  if (poly.empty() || allPts.size() < 3) return;
  const auto inds = mapbox::earcut<uint32_t>(poly);
  for (size_t i = 0; i + 2 < inds.size(); i += 3) {
   const QPointF &p0 = allPts[int(inds[i])];
   const QPointF &p1 = allPts[int(inds[i + 1])];
   const QPointF &p2 = allPts[int(inds[i + 2])];
   const double s2 = (p1.x() - p0.x()) * (p2.y() - p0.y()) - (p1.y() - p0.y()) * (p2.x() - p0.x());
   const bool flip = upward ? (s2 < 0.0) : (s2 > 0.0);
   const QVector3D v0(float(p0.x()), float(p0.y()), float(zM));
   const QVector3D v1(float(flip ? p2.x() : p1.x()), float(flip ? p2.y() : p1.y()), float(zM));
   const QVector3D v2(float(flip ? p1.x() : p2.x()), float(flip ? p1.y() : p2.y()), float(zM));
   pushTri(nodeIdx, matIdx, v0, v1, v2);
  }
 }

 void addExtrudedSolid(int nodeIdx, const QVector<QPolygonF> &rings, double baseZ, double topZ, int topMat, int wallMat) {
  if (rings.isEmpty() || topZ <= baseZ + 0.02) {
   addFlatPoly(nodeIdx, topMat, rings, baseZ + 0.02, true);
   return;
  }
  addFlatPoly(nodeIdx, topMat, rings, topZ, true);
  addFlatPoly(nodeIdx, wallMat, rings, baseZ, false);
  for (int ri = 0; ri < rings.size(); ++ri) {
   QPolygonF ring = cleanRing2D(rings[ri]);
   if (ring.size() < 3) continue;
   const bool ccw = (ringArea(ring) > 0.0);
   if ((ri == 0 && !ccw) || (ri > 0 && ccw)) std::reverse(ring.begin(), ring.end());
   const int n = ring.size();
   for (int i = 0; i < n; ++i) {
    const QPointF &a = ring[i], &b = ring[(i + 1) % n];
    if (QLineF(a, b).length() < 0.03) continue;
    pushQuad(nodeIdx, wallMat,
             {float(a.x()), float(a.y()), float(baseZ)}, {float(b.x()), float(b.y()), float(baseZ)},
             {float(b.x()), float(b.y()), float(topZ)}, {float(a.x()), float(a.y()), float(topZ)});
   }
  }
 }

 void addBuildingWithParapet(int nodeIdx, const QVector<QPolygonF> &rings, double baseZ, double topZ,
                             int roofMat, int capMat, int wallMat, bool allowParapet) {
  if (allowParapet && rings.size() == 1 && (topZ - baseZ) >= 9.0) {
   QPolygonF outer = removeCollinear2D(rings[0]);
   if (outer.size() >= 3) {
    if (ringArea(outer) < 0.0) std::reverse(outer.begin(), outer.end());
    const QPolygonF inner = safeParapetInset2D(outer, 0.35);
    if (!inner.isEmpty()) {
     const double pH = std::clamp((topZ - baseZ) * 0.055, 0.75, 0.95);
     const double deckZ = topZ - pH;
     addFlatPoly(nodeIdx, wallMat, {outer}, baseZ, false);
     for (int i = 0; i < outer.size(); ++i) {
      const QPointF &a = outer[i], &b = outer[(i + 1) % outer.size()];
      if (QLineF(a, b).length() < 0.03) continue;
      pushQuad(nodeIdx, wallMat,
               {float(a.x()), float(a.y()), float(baseZ)}, {float(b.x()), float(b.y()), float(baseZ)},
               {float(b.x()), float(b.y()), float(topZ)}, {float(a.x()), float(a.y()), float(topZ)});
     }
     addFlatPoly(nodeIdx, capMat, {outer, inner}, topZ, true);
     for (int i = 0; i < inner.size(); ++i) {
      const QPointF &a = inner[i], &b = inner[(i + 1) % inner.size()];
      if (QLineF(a, b).length() < 0.03) continue;
      pushQuad(nodeIdx, wallMat,
               {float(b.x()), float(b.y()), float(deckZ)}, {float(a.x()), float(a.y()), float(deckZ)},
               {float(a.x()), float(a.y()), float(topZ)}, {float(b.x()), float(b.y()), float(topZ)});
     }
     addFlatPoly(nodeIdx, roofMat, {inner}, deckZ, true);
     return;
    }
   }
  }
  addExtrudedSolid(nodeIdx, rings, baseZ, topZ, roofMat, wallMat);
 }

 void addDrapedPoly(int nodeIdx, int matIdx, const QVector<QPolygonF> &rings,
                    const std::function<double(const QPointF &)> &zFn, double maxSegM = 12.0) {
  if (rings.isEmpty()) return;
  using Pt = std::array<double, 2>;
  std::vector<std::vector<Pt>> poly;
  QVector<QPointF> allPts;
  for (int ri = 0; ri < rings.size(); ++ri) {
   QPolygonF cr = cleanRing2D(rings[ri]);
   if (cr.size() < 3) continue;
   if (ri == 0 && ringArea(cr) < 0.0) std::reverse(cr.begin(), cr.end());
   if (ri > 0 && ringArea(cr) > 0.0) std::reverse(cr.begin(), cr.end());
   std::vector<Pt> earRing;
   for (int i = 0; i < cr.size(); ++i) {
    const QPointF &a = cr[i], &b = cr[(i + 1) % cr.size()];
    const int steps = std::clamp(int(std::ceil(QLineF(a, b).length() / maxSegM)), 1, 20);
    for (int s = 0; s < steps; ++s) {
     const QPointF p = a + (b - a) * (double(s) / steps);
     earRing.push_back({p.x(), p.y()});
     allPts.append(p);
    }
   }
   poly.push_back(std::move(earRing));
  }
  if (poly.empty() || allPts.size() < 3) return;
  const auto inds = mapbox::earcut<uint32_t>(poly);
  for (size_t i = 0; i + 2 < inds.size(); i += 3) {
   const QPointF &a = allPts[int(inds[i])], &b = allPts[int(inds[i + 1])], &c = allPts[int(inds[i + 2])];
   const double s2 = (b.x() - a.x()) * (c.y() - a.y()) - (b.y() - a.y()) * (c.x() - a.x());
   const QPointF &p1 = (s2 >= 0.0) ? b : c;
   const QPointF &p2 = (s2 >= 0.0) ? c : b;
   pushTri(nodeIdx, matIdx,
           {float(a.x()), float(a.y()), float(zFn(a))},
           {float(p1.x()), float(p1.y()), float(zFn(p1))},
           {float(p2.x()), float(p2.y()), float(zFn(p2))});
  }
 }

 void addBoxTransform(int nodeIdx, int sideMat, int topMat,
                      const QPointF &origin, double baseZ, double yawRad, double scale,
                      double bx0, double bx1, double by0, double by1, double z0,
                      double tx0, double tx1, double ty0, double ty1, double z1) {
  const double cs = std::cos(yawRad) * scale, sn = std::sin(yawRad) * scale;
  auto xform = [&](double lx, double ly, double lz) -> QVector3D {
   return {float(origin.x() + lx * cs - ly * sn), float(origin.y() + lx * sn + ly * cs), float(baseZ + lz * scale)};
  };
  const QVector3D b0 = xform(bx0, by0, z0), b1 = xform(bx1, by0, z0), b2 = xform(bx1, by1, z0), b3 = xform(bx0, by1, z0);
  const QVector3D t0 = xform(tx0, ty0, z1), t1 = xform(tx1, ty0, z1), t2 = xform(tx1, ty1, z1), t3 = xform(tx0, ty1, z1);
  pushQuad(nodeIdx, sideMat, b0, b1, t1, t0);
  pushQuad(nodeIdx, sideMat, b1, b2, t2, t1);
  pushQuad(nodeIdx, sideMat, b2, b3, t3, t2);
  pushQuad(nodeIdx, sideMat, b3, b0, t0, t3);
  pushQuad(nodeIdx, topMat,  t0, t1, t2, t3);
  pushQuad(nodeIdx, sideMat, b3, b2, b1, b0);
 }
};

Studio3DScene buildStudio3DScene(const Project &project,
                                 const QVector<Layer> &layers,
                                 const Palette &palette,
                                 const QString &diagram,
                                 const PlotDesign *plot,
                                 const MassingConfig *massing,
                                 const TerrainGrid *dem,
                                 const QVector<ImportedModel3D> *models3d,
                                 bool for3DPrint) {
 Studio3DScene sc;
 const auto ctx = analyzeSiteForExport(project, layers, palette, diagram, plot, dem);
 const double curbH = ctx.useDem ? 0.0 : 0.15;
 auto tZ = [&](const QPointF &pt) { return ctx.terrainZ(project, dem, pt); };

 const int mGround = sc.getMat("Concrete_Sidewalk", palette.paper, 0.0f, 0.86f);
 const int mCurb   = sc.getMat("Concrete_Curb", palette.paper.darker(112), 0.0f, 0.88f);
 const int mPlinth = sc.getMat("Stone_Plinth", palette.paper.darker(122), 0.0f, 0.90f);
 const int mRoad   = sc.getMat("Asphalt_Road", ctx.roadColor, 0.0f, 0.88f);
 const int mRoadE  = sc.getMat("Asphalt_Road_Edge", ctx.roadColor.darker(115), 0.0f, 0.90f);
 const int mBridge = sc.getMat("Concrete_Bridge", ctx.roadColor.lighter(108), 0.0f, 0.82f);
 const int mBrEdge = sc.getMat("Concrete_Bridge_Edge", ctx.roadColor.darker(120), 0.0f, 0.86f);
 const int mWater  = sc.getMat("Water_Lake", ctx.waterColor, 0.12f, 0.08f);
 const int mGreen  = sc.getMat("Grass_Park", ctx.greenColor, 0.0f, 0.80f);

 // 1. Base Plinth / 3D DEM Terrain (GA_DiaHinh)
 {
  const int nTer = sc.addNode("GA_DiaHinh");
  if (!ctx.useDem) {
   // Solid architectural Maquette Plinth (-4.20 m -> -0.82 m; watertight for 3D printing & Section Cuts!)
   sc.addExtrudedSolid(nTer, {ctx.boundary}, -4.20, for3DPrint ? -0.78 : -0.82, mGround, mPlinth);
  } else {
   const QRectF b = ctx.boundary.boundingRect();
   const int N = 40;
   const double dx = b.width() / N, dy = b.height() / N;
   const double skirtZ = -4.0;
   for (int gy = 0; gy < N; ++gy) {
    for (int gx = 0; gx < N; ++gx) {
     const QPointF p00(b.left() + gx * dx, b.top() + gy * dy);
     const QPointF p10(b.left() + (gx + 1) * dx, b.top() + gy * dy);
     const QPointF p11(b.left() + (gx + 1) * dx, b.top() + (gy + 1) * dy);
     const QPointF p01(b.left() + gx * dx, b.top() + (gy + 1) * dy);
     if (!ctx.boundary.containsPoint((p00 + p11) * 0.5, Qt::OddEvenFill)) continue;
     const double z00 = tZ(p00) - 0.12, z10 = tZ(p10) - 0.12, z11 = tZ(p11) - 0.12, z01 = tZ(p01) - 0.12;
     sc.pushQuad(nTer, mGround,
                 {float(p00.x()), float(p00.y()), float(z00)}, {float(p10.x()), float(p10.y()), float(z10)},
                 {float(p11.x()), float(p11.y()), float(z11)}, {float(p01.x()), float(p01.y()), float(z01)});
     if (for3DPrint) {
      // Bottom cap & perimeter skirt so DEM STL is solid for 3D printing!
      sc.pushQuad(nTer, mPlinth,
                  {float(p01.x()), float(p01.y()), float(skirtZ)}, {float(p11.x()), float(p11.y()), float(skirtZ)},
                  {float(p10.x()), float(p10.y()), float(skirtZ)}, {float(p00.x()), float(p00.y()), float(skirtZ)});
     }
    }
   }
   if (for3DPrint && ctx.boundary.size() >= 3) {
    QPolygonF per = cleanRing2D(ctx.boundary);
    if (ringArea(per) < 0.0) std::reverse(per.begin(), per.end());
    for (int i = 0; i < per.size(); ++i) {
     const QPointF &a = per[i], &b2 = per[(i + 1) % per.size()];
     sc.pushQuad(nTer, mPlinth,
                 {float(a.x()), float(a.y()), float(skirtZ)}, {float(b2.x()), float(b2.y()), float(skirtZ)},
                 {float(b2.x()), float(b2.y()), float(tZ(b2) - 0.12)}, {float(a.x()), float(a.y()), float(tZ(a) - 0.12)});
    }
   }
  }
 }

 // 2. Water (GA_MatNuoc), Roads (GA_GiaoThong), Bridges (GA_Cau), Sidewalks & Quays (GA_ViaHe), Green Planters (GA_CayXanh_Nen)
 if (!ctx.useDem) {
  if (!ctx.waterPolys.isEmpty()) {
   const int nW = sc.addNode("GA_MatNuoc");
   for (const auto &wp : ctx.waterPolys) sc.addExtrudedSolid(nW, wp.rings, -0.80, -0.55, mWater, mWater);
  }
  if (!ctx.roadPolys.isEmpty()) {
   const int nR = sc.addNode("GA_GiaoThong");
   for (const auto &rp : ctx.roadPolys) sc.addExtrudedSolid(nR, rp.rings, -0.80, 0.0, mRoad, mRoadE);
  }
  if (!ctx.bridgePolys.isEmpty()) {
   const int nBr = sc.addNode("GA_Cau");
   for (const auto &bp : ctx.bridgePolys) sc.addExtrudedSolid(nBr, bp.rings, -0.15, 0.45, mBridge, mBrEdge);
  }
  if (!ctx.blockPolys.isEmpty()) {
   const int nV = sc.addNode("GA_ViaHe");
   for (const auto &bp : ctx.blockPolys) sc.addExtrudedSolid(nV, bp.rings, -0.80, curbH, mGround, mCurb);
  }
  if (!ctx.greenPolysClean.isEmpty()) {
   const int nG = sc.addNode("GA_CayXanh_Nen");
   for (const auto &gp : ctx.greenPolysClean) sc.addExtrudedSolid(nG, gp.rings, 0.16, 0.25, mGreen, mCurb);
  }
 } else {
  if (!ctx.roadPolys.isEmpty()) {
   const int nR = sc.addNode("GA_GiaoThong");
   for (const auto &rp : ctx.roadPolys) sc.addDrapedPoly(nR, mRoad, rp.rings, [&](const QPointF &p) { return tZ(p) + 0.14; });
  }
  if (!ctx.bridgePolys.isEmpty()) {
   const int nBr = sc.addNode("GA_Cau");
   for (const auto &bp : ctx.bridgePolys) sc.addDrapedPoly(nBr, mBridge, bp.rings, [&](const QPointF &p) { return tZ(p) + 0.55; });
  }
  if (!ctx.waterPolys.isEmpty()) {
   const int nW = sc.addNode("GA_MatNuoc");
   for (const auto &wp : ctx.waterPolys) {
    double minZ = 1e9, maxZ = -1e9;
    for (const auto &pt : wp.rings[0]) { const double z = tZ(pt); minZ = std::min(minZ, z); maxZ = std::max(maxZ, z); }
    if (std::isfinite(minZ) && (maxZ - minZ) <= 3.5) sc.addFlatPoly(nW, mWater, wp.rings, minZ + 0.08, true);
    else sc.addDrapedPoly(nW, mWater, wp.rings, [&](const QPointF &p) { return tZ(p) + 0.08; });
   }
  }
  if (!ctx.rawGreens.isEmpty()) {
   const int nG = sc.addNode("GA_CayXanh_Nen");
   for (const auto &gp : ctx.rawGreens) sc.addDrapedPoly(nG, mGreen, gp.rings, [&](const QPointF &p) { return tZ(p) + 0.06; }, 16.0);
  }
 }

 // 3. Buildings: Context (GA_CongTrinh), Estimated (GA_CongTrinh_UocLuong), Plot Cutout (GA_HienTrang_GiaiToa)
 int nBld = -1, nEst = -1, nClr = -1;
 for (const auto &b : ctx.buildings) {
  double baseZ = 0.0;
  double datumZ = curbH;
  if (ctx.useDem && !b.rings[0].isEmpty()) {
   double minZ = tZ(b.cen), sumZ = minZ;
   int cnt = 1;
   for (const auto &v : b.rings[0]) { const double vz = tZ(v); minZ = std::min(minZ, vz); sumZ += vz; ++cnt; }
   datumZ = sumZ / double(cnt);
   baseZ = minZ - 1.5;
  }
  QVector<QPolygonF> rings = b.rings;
  if (!for3DPrint && rings.size() == 1) rings[0] = safeMicroInset2D(rings[0], 0.015);
  const QColor col = b.insidePlot ? QColor("#d9c6c0") : (b.estimated ? b.color.lighter(105) : b.color);
  const int mRoof = sc.getMat(b.insidePlot ? "Plaster_Demolish_Roof" : "Plaster_Roof", col.darker(103), 0.0f, 0.85f);
  const int mCap  = sc.getMat(b.insidePlot ? "Plaster_Demolish_Cap" : "Plaster_Parapet", col.lighter(104), 0.0f, 0.82f);
  const int mWall = sc.getMat(b.insidePlot ? "Plaster_Demolish_Wall" : "Plaster_Wall", col.darker(108), 0.0f, 0.84f);

  int targetNode = -1;
  if (b.insidePlot) {
   if (for3DPrint && massing && massing->enabled) continue; // Keep 3D print buildable plot clean when proposed massing is active!
   if (nClr < 0) nClr = sc.addNode("GA_HienTrang_GiaiToa");
   targetNode = nClr;
  } else if (b.estimated) {
   if (nEst < 0) nEst = sc.addNode("GA_CongTrinh_UocLuong");
   targetNode = nEst;
  } else {
   if (nBld < 0) nBld = sc.addNode("GA_CongTrinh");
   targetNode = nBld;
  }
  sc.addBuildingWithParapet(targetNode, rings, baseZ, datumZ + b.height, mRoof, mCap, mWall, !b.insidePlot && !for3DPrint);
 }

 // 4. Trees (GA_CayXanh), Low-Poly Cars (GA_XeCo), Low-Poly People (GA_Nguoi_TienIch) — skipped for 3D Print STL so thin pieces don't break!
 if (!for3DPrint) {
  if (!ctx.treePoints.isEmpty()) {
   const int nTr = sc.addNode("GA_CayXanh");
   const int mBark = sc.getMat("Wood_Bark", QColor(154, 140, 128), 0.0f, 0.90f);
   const int mLeaf[3] = {
    sc.getMat("Foliage_Pastel_Sage", QColor(168, 198, 161), 0.0f, 0.78f),
    sc.getMat("Foliage_Pastel_Mint", QColor(192, 214, 174), 0.0f, 0.78f),
    sc.getMat("Foliage_Pastel_Moss", QColor(145, 179, 143), 0.0f, 0.78f)
   };
   static constexpr double c6[6] = {1.0, 0.5, -0.5, -1.0, -0.5, 0.5};
   static constexpr double s6[6] = {0.0, 0.8660254, 0.8660254, 0.0, -0.8660254, -0.8660254};
   for (const auto &tp : ctx.treePoints) {
    const uint32_t h = expSpatialHash(tp.x(), tp.y(), 11u);
    const double s = 0.86 + double((h >> 8) % 33u) * 0.01;
    const double gz = tZ(tp) + curbH;
    const int lm = mLeaf[int((h >> 16) % 3u)];
    // Tapered hexagonal trunk + sculpted architectural 3-tier crown
    for (int i = 0; i < 6; ++i) {
     const int j = (i + 1) % 6;
     sc.pushQuad(nTr, mBark,
                 {float(tp.x() + c6[i] * 0.22 * s), float(tp.y() + s6[i] * 0.22 * s), float(gz)},
                 {float(tp.x() + c6[j] * 0.22 * s), float(tp.y() + s6[j] * 0.22 * s), float(gz)},
                 {float(tp.x() + c6[j] * 0.14 * s), float(tp.y() + s6[j] * 0.14 * s), float(gz + 2.5 * s)},
                 {float(tp.x() + c6[i] * 0.14 * s), float(tp.y() + s6[i] * 0.14 * s), float(gz + 2.5 * s)});
     const double r1 = 2.45 * s, r2 = 1.75 * s;
     const double z0 = gz + 2.2 * s, z1 = gz + 4.1 * s, z2 = gz + 6.0 * s, z3 = gz + 7.2 * s;
     const QVector3D pBot(float(tp.x()), float(tp.y()), float(z0));
     const QVector3D pTop(float(tp.x()), float(tp.y()), float(z3));
     const QVector3D l0(float(tp.x() + c6[i] * r1), float(tp.y() + s6[i] * r1), float(z1));
     const QVector3D l1(float(tp.x() + c6[j] * r1), float(tp.y() + s6[j] * r1), float(z1));
     const QVector3D u0(float(tp.x() + c6[i] * r2), float(tp.y() + s6[i] * r2), float(z2));
     const QVector3D u1(float(tp.x() + c6[j] * r2), float(tp.y() + s6[j] * r2), float(z2));
     sc.pushTri(nTr, lm, pBot, l1, l0);
     sc.pushQuad(nTr, lm, l0, l1, u1, u0);
     sc.pushTri(nTr, lm, u0, u1, pTop);
    }
   }
  }

  // Wide-road-only Low-Poly Cars (7 architectural metallic/glossy paints + dark glossy glass + rubber tires!)
  if (!ctx.roadSegments.isEmpty()) {
   const int nCars = sc.addNode("GA_XeCo");
   const int mGlass = sc.getMat("Glass_Car", QColor(42, 54, 66, 235), 0.20f, 0.06f);
   const int mTire  = sc.getMat("Rubber_Tire", QColor(42, 42, 46), 0.0f, 0.92f);
   const int mPaints[7] = {
    sc.getMat("CarPaint_WhitePearl", QColor(240, 241, 243), 0.25f, 0.28f),
    sc.getMat("CarPaint_Silver",     QColor(200, 205, 212), 0.45f, 0.26f),
    sc.getMat("CarPaint_SlateBlue",  QColor(108, 127, 146), 0.35f, 0.28f),
    sc.getMat("CarPaint_Champagne",  QColor(207, 199, 186), 0.35f, 0.30f),
    sc.getMat("CarPaint_Graphite",   QColor(93,  98,  106), 0.40f, 0.28f),
    sc.getMat("CarPaint_SageTeal",   QColor(123, 145, 144), 0.30f, 0.30f),
    sc.getMat("CarPaint_Burgundy",   QColor(143, 80,  84),  0.35f, 0.28f)
   };
   QVector<QPointF> placedCars;
   auto carFits = [&](const QPointF &c, const QPointF &fwd, const QPointF &rt, bool isBr) -> bool {
    const QPointF pts[5] = {c, c + fwd * 2.25 + rt * 0.9, c + fwd * 2.25 - rt * 0.9, c - fwd * 2.25 + rt * 0.9, c - fwd * 2.25 - rt * 0.9};
    const QPainterPath &cor = isBr ? ctx.mergedBridges : ctx.mergedRoads;
    for (const auto &p : pts) {
     if (!ctx.boundaryPath.isEmpty() && !ctx.boundaryPath.contains(p)) return false;
     if (!cor.isEmpty() && !cor.contains(p)) return false;
     if (!isBr && !ctx.clippedWater.isEmpty() && ctx.clippedWater.contains(p)) return false;
     if (ctx.hitsBuilding(p, 0.45)) return false;
    }
    return true;
   };
   for (const auto &seg : ctx.roadSegments) {
    if (!seg.driveable || placedCars.size() >= 55) continue;
    const QPointF d = seg.b - seg.a;
    const double len = std::hypot(d.x(), d.y());
    if (len < 18.0) continue;
    const QPointF fwd(d.x() / len, d.y() / len), rt(fwd.y(), -fwd.x());
    const double yaw = std::atan2(d.y(), d.x());
    const int nVeh = std::min(3, std::max(1, int(len / 52.0)));
    for (int k = 0; k < nVeh && placedCars.size() < 55; ++k) {
     const QPointF mid = seg.a + d * ((double(k) + 0.5) / double(nVeh));
     const double off = (seg.widthM >= 7.5) ? std::clamp(seg.widthM * 0.22, 1.4, 2.5) : 0.85;
     QPointF pt = mid + rt * off;
     bool ok = carFits(pt, fwd, rt, seg.isBridge);
     if (!ok && seg.widthM < 7.5) { pt = mid; ok = carFits(pt, fwd, rt, seg.isBridge); }
     if (!ok) continue;
     bool near = false;
     for (const auto &pc : placedCars) if ((pc.x() - pt.x()) * (pc.x() - pt.x()) + (pc.y() - pt.y()) * (pc.y() - pt.y()) < 400.0) { near = true; break; }
     if (near) continue;
     const uint32_t h = expSpatialHash(pt.x(), pt.y(), 37u);
     const int pm = mPaints[int((h >> 8) % 7u)];
     const double z0 = tZ(pt) + (seg.isBridge ? (ctx.useDem ? 0.56 : 0.45) : (ctx.useDem ? 0.14 : 0.0));
     const double dir = (h & 1u) ? yaw : (yaw + M_PI);
     const bool suv = ((h >> 4) & 1u) != 0;
     sc.addBoxTransform(nCars, pm, pm, pt, z0, dir, 1.0, -2.20, 2.22, -0.89, 0.89, 0.26, -2.12, 2.12, -0.85, 0.85, suv ? 0.90 : 0.78);
     sc.addBoxTransform(nCars, mGlass, pm, pt, z0, dir, 1.0, suv ? -1.98 : -1.40, 0.78, -0.82, 0.82, suv ? 0.90 : 0.78,
                        suv ? -1.72 : -0.95, 0.26, -0.66, 0.66, suv ? 1.62 : 1.38);
     for (double wx : {-1.34, 1.34}) for (double wy : {-0.80, 0.80}) {
      sc.addBoxTransform(nCars, mTire, mTire, pt, z0, dir, 1.0, wx - 0.30, wx + 0.30, wy - 0.11, wy + 0.11, 0.0,
                         wx - 0.24, wx + 0.24, wy - 0.11, wy + 0.11, 0.56);
     }
     placedCars.append(pt);
    }
   }

   // Architectural Low-Poly Scale People along sidewalks & parks (GA_Nguoi_TienIch)
   const int nPpl = sc.addNode("GA_Nguoi_TienIch");
   const int mFig[4] = {
    sc.getMat("Figure_Charcoal", QColor(88, 92, 98), 0.0f, 0.86f),
    sc.getMat("Figure_WarmGray", QColor(140, 135, 128), 0.0f, 0.86f),
    sc.getMat("Figure_Sand",     QColor(186, 177, 165), 0.0f, 0.86f),
    sc.getMat("Figure_Slate",    QColor(112, 124, 136), 0.0f, 0.86f)
   };
   QVector<QPointF> placedPpl;
   auto addPerson = [&](const QPointF &pt, double yaw, double zOff, uint32_t salt) -> bool {
    if (placedPpl.size() >= 90) return false;
    if (!ctx.boundaryPath.isEmpty() && !ctx.boundaryPath.contains(pt)) return false;
    if (!ctx.mergedRoads.isEmpty() && ctx.mergedRoads.contains(pt)) return false;
    if (!ctx.mergedBridges.isEmpty() && ctx.mergedBridges.contains(pt)) return false;
    if (!ctx.clippedWater.isEmpty() && ctx.clippedWater.contains(pt)) return false;
    if (ctx.hasActivePlot && ctx.plotPoly.containsPoint(pt, Qt::OddEvenFill)) return false;
    if (ctx.hitsBuilding(pt, 0.5)) return false;
    const uint32_t h = expSpatialHash(pt.x(), pt.y(), salt);
    const int fm = mFig[int((h >> 6) % 4u)];
    const double s = 0.94 + double((h >> 12) % 13u) * 0.01;
    const double gz = tZ(pt) + zOff;
    sc.addBoxTransform(nPpl, fm, fm, pt, gz, yaw, s, -0.09, 0.09, -0.14, 0.14, 0.0, -0.10, 0.10, -0.21, 0.21, 1.40);
    sc.addBoxTransform(nPpl, fm, fm, pt, gz, yaw, s, -0.08, 0.08, -0.08, 0.08, 1.44, -0.07, 0.07, -0.07, 0.07, 1.70);
    placedPpl.append(pt);
    return true;
   };
   for (const auto &seg : ctx.roadSegments) {
    if (seg.isBridge || placedPpl.size() >= 90) continue;
    const QPointF d = seg.b - seg.a;
    const double len = std::hypot(d.x(), d.y());
    if (len < 18.0) continue;
    const QPointF side(-d.y() / len, d.x() / len);
    const double yaw = std::atan2(d.y(), d.x());
    const QPointF pt = seg.a + d * 0.4 + side * (seg.widthM * 0.5 + 1.35);
    bool near = false;
    for (const auto &pp : placedPpl) if ((pp.x() - pt.x()) * (pp.x() - pt.x()) + (pp.y() - pt.y()) * (pp.y() - pt.y()) < 225.0) { near = true; break; }
    if (!near) addPerson(pt, yaw, curbH, 73u);
   }
   for (const auto &pp : ctx.plazaPoints) {
    if (placedPpl.size() >= 90) break;
    addPerson(pp, 0.6, ctx.useDem ? 0.06 : 0.25, 97u);
   }
  }
 }

 // 5. Design Plot Boundary (GA_RanhKhuDat) & Proposed Massing (GA_PhuongAn)
 if (ctx.hasActivePlot) {
  if (!for3DPrint) {
   const int nPlot = sc.addNode("GA_RanhKhuDat");
   QColor pc = plot->strokeColor.isValid() ? plot->strokeColor : QColor("#e11d48");
   pc.setAlpha(130);
   const int mPlot = sc.getMat("Plot_Highlight", pc, 0.0f, 0.70f);
   const double pz = tZ(ctx.plotBounds.center()) + (ctx.useDem ? 0.16 : 0.26);
   sc.addExtrudedSolid(nPlot, {ctx.plotPoly}, pz, pz + 0.08, mPlot, mPlot);
  }
  if (massing && massing->enabled) {
   const auto mm = evaluateMassing(*plot, *massing);
   if (mm.valid) {
    const int nMass = sc.addNode("GA_PhuongAn");
    const QColor mc = massing->accentColor.isValid() ? massing->accentColor : QColor("#d2643c");
    const int mPodR = sc.getMat("Proposal_Podium_Roof", mc.lighter(108), 0.0f, 0.75f);
    const int mPodW = sc.getMat("Proposal_Podium_Wall", mc, 0.0f, 0.78f);
    const int mTowR = sc.getMat("Proposal_Tower_Roof", mc.lighter(118), 0.0f, 0.72f);
    const int mTowW = sc.getMat("Proposal_Tower_Wall", mc.darker(106), 0.0f, 0.76f);
    const double baseZ = tZ(ctx.plotBounds.center());
    const double datumZ = baseZ + curbH;
    const double podTop = datumZ + mm.podiumHeightM;
    if (massing->podiumFloors > 0 && mm.podiumRing.size() >= 3) {
     sc.addExtrudedSolid(nMass, {mm.podiumRing}, baseZ, podTop, mPodR, mPodW);
    }
    if (massing->towerFloors > 0 && mm.towerRing.size() >= 3) {
     const double towBase = (massing->podiumFloors > 0) ? podTop : baseZ;
     const double towTop = (massing->podiumFloors > 0 ? podTop : datumZ) + mm.towerHeightM;
     sc.addExtrudedSolid(nMass, {mm.towerRing}, towBase, towTop, mTowR, mTowW);
    }
   }
  }
 }

 // 6. Imported 3D Models (GA_MoHinh3D)
 if (models3d && !models3d->isEmpty()) {
  int nM3d = -1;
  for (const auto &mdl : *models3d) {
   if (!mdl.visible || !mdl.valid()) continue;
   if (nM3d < 0) nM3d = sc.addNode("GA_MoHinh3D");
   const QMatrix4x4 wm = mdl.worldMatrix(tZ({mdl.x, mdl.y}) + curbH);
   for (int i = 0; i + 2 < mdl.rawTriangles.size(); i += 3) {
    const auto &v0 = mdl.rawTriangles[i], &v1 = mdl.rawTriangles[i + 1], &v2 = mdl.rawTriangles[i + 2];
    const QColor col = mdl.overrideColor
     ? mdl.tintColor
     : QColor::fromRgbF(std::clamp(v0.r, 0.0f, 1.0f), std::clamp(v0.g, 0.0f, 1.0f),
                        std::clamp(v0.b, 0.0f, 1.0f), std::clamp(v0.a, 0.0f, 1.0f));
    const int mIdx = sc.getMat("Model3D_Mat", col, 0.05f, 0.75f);
    sc.pushTri(nM3d, mIdx, wm.map({v0.x, v0.y, v0.z}), wm.map({v1.x, v1.y, v1.z}), wm.map({v2.x, v2.y, v2.z}));
   }
  }
 }

 return sc;
}

// DXF helpers
void writeDxfLwPolyline(QTextStream &s, const QPolygonF &ring, const QString &layer, bool closed,
                        double thickness = 0.0, const QString &ltype = {}) {
 int n = ring.size();
 if (closed && n > 1 && ring.first() == ring.last()) --n;
 if (n < 2) return;
 s << "0\nLWPOLYLINE\n8\n" << layer << "\n";
 if (!ltype.isEmpty()) s << "6\n" << ltype << "\n";
 s << "90\n" << n << "\n70\n" << (closed ? 1 : 0) << "\n";
 if (thickness > 0.05) s << "39\n" << QString::number(thickness, 'f', 3) << "\n";
 for (int i = 0; i < n; ++i) {
  s << "10\n" << QString::number(ring[i].x(), 'f', 4) << "\n20\n" << QString::number(ring[i].y(), 'f', 4) << "\n";
 }
}

void writeDxfText(QTextStream &s, const QString &layer, double x, double y, double height,
                  const QString &text, double rotDeg = 0.0) {
 s << "0\nTEXT\n8\n" << layer
   << "\n10\n" << QString::number(x, 'f', 3) << "\n20\n" << QString::number(y, 'f', 3) << "\n30\n0\n"
   << "40\n" << QString::number(height, 'f', 2) << "\n";
 if (std::abs(rotDeg) > 0.1) s << "50\n" << QString::number(rotDeg, 'f', 2) << "\n";
 s << "1\n" << text << "\n";
}

void writeDxf3DFace(QTextStream &s, const QString &layer, const Vertex &a, const Vertex &b, const Vertex &c) {
 s << "0\n3DFACE\n8\n" << layer
   << "\n10\n" << a.x << "\n20\n" << a.y << "\n30\n" << a.z
   << "\n11\n" << b.x << "\n21\n" << b.y << "\n31\n" << b.z
   << "\n12\n" << c.x << "\n22\n" << c.y << "\n32\n" << c.z
   << "\n13\n" << c.x << "\n23\n" << c.y << "\n33\n" << c.z << "\n";
}

} // namespace

DccApps detectDccApps() {
 DccApps apps;
#ifdef Q_OS_WIN
 const QString pf = qEnvironmentVariable("ProgramFiles", "C:/Program Files");
 apps.sketchup = findLatestApp(pf + "/SketchUp", QRegularExpression("^SketchUp\\s+\\d{4}", QRegularExpression::CaseInsensitiveOption), "SketchUp.exe");
 apps.blender  = findLatestApp(pf + "/Blender Foundation", QRegularExpression("^Blender", QRegularExpression::CaseInsensitiveOption), "blender.exe");
 apps.autocad  = findLatestApp(pf + "/Autodesk", QRegularExpression("^AutoCAD\\s+\\d{4}", QRegularExpression::CaseInsensitiveOption), "acad.exe");
 apps.rhino    = findLatestApp(pf, QRegularExpression("^Rhino\\s+\\d+", QRegularExpression::CaseInsensitiveOption), "System/Rhino.exe");
#elif defined(Q_OS_MACOS)
 const QString appRoot = QStringLiteral("/Applications");
 apps.sketchup = findLatestApp(appRoot, QRegularExpression("^SketchUp\\s+\\d{4}", QRegularExpression::CaseInsensitiveOption), "SketchUp.app/Contents/MacOS/SketchUp");
 if (!apps.sketchup.found() && QFileInfo::exists(appRoot + "/SketchUp.app/Contents/MacOS/SketchUp")) {
  apps.sketchup = {QStringLiteral("SketchUp"), appRoot + "/SketchUp.app/Contents/MacOS/SketchUp"};
 }
 if (QFileInfo::exists(appRoot + "/Blender.app/Contents/MacOS/Blender")) {
  apps.blender = {QStringLiteral("Blender"), appRoot + "/Blender.app/Contents/MacOS/Blender"};
 } else {
  apps.blender = findLatestApp(appRoot, QRegularExpression("^Blender", QRegularExpression::CaseInsensitiveOption), "Blender.app/Contents/MacOS/Blender");
 }
 {
  QDir acadDir(appRoot + "/Autodesk");
  if (acadDir.exists()) {
   auto entries = acadDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
   std::sort(entries.begin(), entries.end(), [](const QString &a, const QString &b) { return a > b; });
   const QRegularExpression pat("^AutoCAD\\s+\\d{4}", QRegularExpression::CaseInsensitiveOption);
   for (const auto &name : entries) {
    if (!pat.match(name).hasMatch()) continue;
    const QString bundle = acadDir.filePath(name + "/" + name + ".app");
    if (QFileInfo::exists(bundle)) { apps.autocad = {name, bundle}; break; }
   }
  }
 }
 for (const QString &rhinoName : {QStringLiteral("Rhino 8.app"), QStringLiteral("Rhino 7.app"), QStringLiteral("Rhinoceros.app")}) {
  const QString bundle = appRoot + "/" + rhinoName;
  if (QFileInfo::exists(bundle)) { apps.rhino = {rhinoName.chopped(4), bundle}; break; }
 }
#endif
 return apps;
}

// ============================================================================
// 1. Studio-Pro AutoCAD .DXF Exporter
//    - Proper LTYPE table (CONTINUOUS, DASHED, CENTER) + 19 architectural CAD layers
//    - Boolean-merged road curb edges (GA_ROAD_CURBS) + dashed centerlines (GA_ROAD_CENTER) + GA_BRIDGES
//    - Clipped Water (GA_WATER) + Clipped Boolean Parks (GA_GREEN) + Plot Cutout (GA_DEMOLISH_IN_PLOT)
//    - Building height/floor labels (GA_BLD_LABELS), rotated Street Names (GA_ROAD_NAMES), Tree blocks (GA_TREES)
//    - Architectural North Arrow + Metric Graphic Scale Bar + Titleblock (GA_TITLEBLOCK)
// ============================================================================
bool exportDxf(const Project &project,
               const QVector<Layer> &layers,
               const Palette &palette,
               const QString &diagram,
               const QString &filePath,
               const PlotDesign *plot,
               const MassingConfig *massing,
               const TerrainGrid *dem,
               const QVector<ImportedModel3D> *models3d) {
 QSaveFile out(filePath);
 if (!out.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
 QTextStream s(&out);
 s.setEncoding(QStringConverter::Utf8);
 s.setRealNumberNotation(QTextStream::FixedNotation);
 s.setRealNumberPrecision(4);

 const auto ctx = analyzeSiteForExport(project, layers, palette, diagram, plot, dem);

 struct DxfLayerDef { const char *name; int aci; const char *ltype; };
 const QVector<DxfLayerDef> cadLayers = {
  {"GA_BOUNDARY",        1,   "CONTINUOUS"},
  {"GA_PLOT",            1,   "DASHED"},
  {"GA_DEMOLISH_IN_PLOT",14,  "DASHED"},
  {"GA_PROPOSED",        30,  "CONTINUOUS"},
  {"GA_BUILDINGS",       7,   "CONTINUOUS"},
  {"GA_BUILDINGS_EST",   9,   "CONTINUOUS"},
  {"GA_BLD_LABELS",      252, "CONTINUOUS"},
  {"GA_ROAD_CURBS",      8,   "CONTINUOUS"},
  {"GA_ROAD_CENTER",     253, "CENTER"},
  {"GA_ROADS",           8,   "CONTINUOUS"},
  {"GA_BRIDGES",         40,  "CONTINUOUS"},
  {"GA_ROAD_NAMES",      2,   "CONTINUOUS"},
  {"GA_GREEN",           3,   "CONTINUOUS"},
  {"GA_WATER",           5,   "CONTINUOUS"},
  {"GA_TREES",           92,  "CONTINUOUS"},
  {"GA_PARCELS",         6,   "CONTINUOUS"},
  {"GA_CONTOURS",        252, "CONTINUOUS"},
  {"GA_CONTOUR_LABELS",  251, "CONTINUOUS"},
  {"GA_IMPORTED_3D",     40,  "CONTINUOUS"},
  {"GA_TITLEBLOCK",      7,   "CONTINUOUS"},
  {"GA_OTHER",           8,   "CONTINUOUS"}
 };

 s << "0\nSECTION\n2\nHEADER\n9\n$INSUNITS\n70\n6\n9\n$MEASUREMENT\n70\n1\n0\nENDSEC\n";
 s << "0\nSECTION\n2\nTABLES\n";
 // LTYPE table
 s << "0\nTABLE\n2\nLTYPE\n70\n3\n"
   << "0\nLTYPE\n2\nCONTINUOUS\n70\n0\n3\nSolid line\n72\n65\n73\n0\n40\n0.0\n"
   << "0\nLTYPE\n2\nDASHED\n70\n0\n3\nDashed __ __ __\n72\n65\n73\n2\n40\n3.0\n49\n2.0\n49\n-1.0\n"
   << "0\nLTYPE\n2\nCENTER\n70\n0\n3\nCenter ____ _ ____\n72\n65\n73\n4\n40\n6.0\n49\n3.5\n49\n-0.75\n49\n1.0\n49\n-0.75\n"
   << "0\nENDTAB\n";
 // LAYER table
 s << "0\nTABLE\n2\nLAYER\n70\n" << cadLayers.size() << "\n";
 for (const auto &l : cadLayers) {
  s << "0\nLAYER\n2\n" << l.name << "\n70\n0\n62\n" << l.aci << "\n6\n" << l.ltype << "\n";
 }
 s << "0\nENDTAB\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n";

 // 1. Site boundary
 writeDxfLwPolyline(s, ctx.boundary, "GA_BOUNDARY", true, 0.0);

 // 2. Boolean-Merged Road Curbs (ZERO intersection X-lines!) + Bridges + Dashed Road Centerlines
 for (const auto &rp : ctx.roadPolys) {
  for (const auto &ring : rp.rings) writeDxfLwPolyline(s, ring, "GA_ROAD_CURBS", true, 0.0);
 }
 for (const auto &bp : ctx.bridgePolys) {
  for (const auto &ring : bp.rings) writeDxfLwPolyline(s, ring, "GA_BRIDGES", true, 0.45);
 }
 for (const auto &rl : ctx.roadLines) {
  writeDxfLwPolyline(s, rl.polyline, "GA_ROAD_CENTER", false, 0.0, "CENTER");
 }

 // 3. Clipped Water & Boolean-Cleaned Parks
 for (const auto &wp : ctx.waterPolys) {
  for (const auto &ring : wp.rings) writeDxfLwPolyline(s, ring, "GA_WATER", true, 0.0);
 }
 for (const auto &gp : ctx.greenPolysClean) {
  for (const auto &ring : gp.rings) writeDxfLwPolyline(s, ring, "GA_GREEN", true, 0.0);
 }

 // 4. Buildings (separated into Context, Estimated, Plot Cutout + Height/Floor Labels!)
 for (const auto &b : ctx.buildings) {
  const QString ln = b.insidePlot ? QStringLiteral("GA_DEMOLISH_IN_PLOT")
                                  : (b.estimated ? QStringLiteral("GA_BUILDINGS_EST") : QStringLiteral("GA_BUILDINGS"));
  for (const auto &ring : b.rings) writeDxfLwPolyline(s, ring, ln, true, b.height);
  if (!b.insidePlot && !b.estimated && std::abs(ringArea(b.rings[0])) >= 140.0 && b.height >= 4.0) {
   const int fl = std::max(1, int(qRound(b.height / 3.3)));
   writeDxfText(s, "GA_BLD_LABELS", b.cen.x() - 3.5, b.cen.y() - 1.0, 2.2,
                QStringLiteral("%1m (%2F)").arg(qRound(b.height)).arg(fl));
  }
 }

 // 5. Rotated Street Names (GA_ROAD_NAMES)
 for (const auto &sl : ctx.streetLabels) {
  writeDxfText(s, "GA_ROAD_NAMES", sl.pos.x(), sl.pos.y(), 3.2, sl.text, sl.angleDeg);
 }

 // 6. Architectural Tree Symbols (canopy circle + center cross mark on GA_TREES)
 for (const auto &tp : ctx.treePoints) {
  const double r = 2.6;
  s << "0\nCIRCLE\n8\nGA_TREES\n10\n" << tp.x() << "\n20\n" << tp.y() << "\n30\n0\n40\n" << r << "\n";
  s << "0\nLINE\n8\nGA_TREES\n10\n" << (tp.x() - 0.6) << "\n20\n" << tp.y() << "\n30\n0\n11\n" << (tp.x() + 0.6) << "\n21\n" << tp.y() << "\n31\n0\n";
  s << "0\nLINE\n8\nGA_TREES\n10\n" << tp.x() << "\n20\n" << (tp.y() - 0.6) << "\n30\n0\n11\n" << tp.x() << "\n21\n" << (tp.y() + 0.6) << "\n31\n0\n";
 }

 // 7. Design Plot (GA_PLOT) & Proposed Concept Massing (GA_PROPOSED)
 if (ctx.hasActivePlot) {
  writeDxfLwPolyline(s, ctx.plotPoly, "GA_PLOT", true, 0.0, "DASHED");
  if (massing && massing->enabled) {
   const auto mm = evaluateMassing(*plot, *massing);
   if (mm.valid) {
    if (massing->podiumFloors > 0) writeDxfLwPolyline(s, mm.podiumRing, "GA_PROPOSED", true, mm.podiumHeightM);
    if (massing->towerFloors > 0) writeDxfLwPolyline(s, mm.towerRing, "GA_PROPOSED", true, mm.totalHeightM);
    Mesh propMesh;
    appendMassingToMesh(propMesh, *plot, *massing, 0.0);
    for (int i = 0; i + 2 < propMesh.triangles.size(); i += 3) {
     writeDxf3DFace(s, "GA_PROPOSED", propMesh.triangles[i], propMesh.triangles[i + 1], propMesh.triangles[i + 2]);
    }
   }
  }
 }

 // 8. Imported 3D models (GA_IMPORTED_3D footprints + 3DFACE up to 24k tris)
 if (models3d && !models3d->isEmpty()) {
  Mesh impMesh;
  appendImportedModelsToMesh(impMesh, *models3d);
  for (const auto &m : *models3d) {
   if (m.visible && m.valid()) writeDxfLwPolyline(s, m.worldFootprint2D(), "GA_IMPORTED_3D", true, 0.0);
  }
  const int maxFaces = std::min<int>(impMesh.triangles.size() / 3, 24000);
  for (int i = 0; i < maxFaces; ++i) {
   writeDxf3DFace(s, "GA_IMPORTED_3D", impMesh.triangles[i * 3], impMesh.triangles[i * 3 + 1], impMesh.triangles[i * 3 + 2]);
  }
 }

 // 9. Topographic DEM Contours + Elevation Labels (GA_CONTOURS, GA_CONTOUR_LABELS)
 const auto contours = extractDemContourSegments(project, dem, 44);
 QSet<int> labeledElevs;
 for (const auto &cs : contours) {
  s << "0\nLINE\n8\nGA_CONTOURS\n10\n" << cs.a.x() << "\n20\n" << cs.a.y() << "\n30\n" << cs.elev
    << "\n11\n" << cs.b.x() << "\n21\n" << cs.b.y() << "\n31\n" << cs.elev << "\n";
  const int key = qRound(cs.elev * 10.0);
  if (!labeledElevs.contains(key)) {
   labeledElevs.insert(key);
   writeDxfText(s, "GA_CONTOUR_LABELS", (cs.a.x() + cs.b.x()) * 0.5, (cs.a.y() + cs.b.y()) * 0.5, 2.4,
                QStringLiteral("+%1m").arg(QString::number(cs.elev, 'f', 1)));
  }
 }

 // 10. Architectural North Arrow + Metric Graphic Scale Bar (0-50-100-200m) + Site Titleblock (GA_TITLEBLOCK)
 {
  const QRectF b = ctx.boundary.boundingRect();
  const double baseX = b.left();
  const double baseY = b.top() - 48.0; // Below site in Y-up CAD coords (note: top() is minY in QRectF)
  // Graphic Scale Bar (200 m total, 50 m ticks)
  const double barY = baseY;
  writeDxfLwPolyline(s, QPolygonF{{baseX, barY}, {baseX + 200.0, barY}, {baseX + 200.0, barY + 6.0}, {baseX, barY + 6.0}}, "GA_TITLEBLOCK", true);
  for (double tx : {50.0, 100.0, 150.0}) {
   s << "0\nLINE\n8\nGA_TITLEBLOCK\n10\n" << (baseX + tx) << "\n20\n" << barY << "\n30\n0\n11\n" << (baseX + tx) << "\n21\n" << (barY + 6.0) << "\n31\n0\n";
  }
  writeDxfText(s, "GA_TITLEBLOCK", baseX, barY - 8.5, 4.5, QStringLiteral("0"));
  writeDxfText(s, "GA_TITLEBLOCK", baseX + 46.0, barY - 8.5, 4.5, QStringLiteral("50"));
  writeDxfText(s, "GA_TITLEBLOCK", baseX + 94.0, barY - 8.5, 4.5, QStringLiteral("100"));
  writeDxfText(s, "GA_TITLEBLOCK", baseX + 190.0, barY - 8.5, 4.5, QStringLiteral("200 m"));

  // Architectural North Arrow (+Y = True North)
  const double nx = b.right() - 28.0, ny = baseY + 12.0;
  s << "0\nCIRCLE\n8\nGA_TITLEBLOCK\n10\n" << nx << "\n20\n" << ny << "\n30\n0\n40\n14.0\n";
  writeDxfLwPolyline(s, QPolygonF{{nx, ny + 18.0}, {nx - 6.0, ny - 4.0}, {nx, ny + 1.0}, {nx + 6.0, ny - 4.0}}, "GA_TITLEBLOCK", true);
  writeDxfText(s, "GA_TITLEBLOCK", nx - 3.2, ny + 21.0, 7.0, QStringLiteral("N"));

  // Site Metadata Title
  writeDxfText(s, "GA_TITLEBLOCK", baseX, barY + 13.0, 7.5, project.site.name);
  writeDxfText(s, "GA_TITLEBLOCK", baseX + 230.0, barY + 1.0, 4.2,
               QStringLiteral("GROUNDATLAS CAD (1:1 METRES) | LAT %1 LON %2 | %3 BUILDINGS")
                .arg(project.site.lat, 0, 'f', 5).arg(project.site.lon, 0, 'f', 5).arg(ctx.buildings.size()));
 }

 s << "0\nENDSEC\n0\nEOF\n";
 s.flush();
 return out.commit();
}

bool exportSectionDxf(const SectionData &section, const QString &siteName, const QString &filePath) {
 if (section.length < 1.0) return false;
 QSaveFile out(filePath);
 if (!out.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
 QTextStream s(&out);
 s.setEncoding(QStringConverter::Utf8);
 s.setRealNumberNotation(QTextStream::FixedNotation);
 s.setRealNumberPrecision(4);

 const QVector<QPair<QString, int>> cadLayers = {
  {"SEC_GROUND", 8}, {"SEC_CUT_BUILDINGS", 7}, {"SEC_PROPOSED", 30}, {"SEC_SKYLINE", 9},
  {"SEC_WATER", 5}, {"SEC_ROADS", 30}, {"SEC_GREEN", 3}, {"SEC_ANNOTATIONS", 2}
 };
 s << "0\nSECTION\n2\nHEADER\n9\n$INSUNITS\n70\n6\n9\n$MEASUREMENT\n70\n1\n0\nENDSEC\n";
 s << "0\nSECTION\n2\nTABLES\n0\nTABLE\n2\nLAYER\n70\n" << cadLayers.size() << "\n";
 for (const auto &p : cadLayers) {
  s << "0\nLAYER\n2\n" << p.first << "\n70\n0\n62\n" << p.second << "\n6\nCONTINUOUS\n";
 }
 s << "0\nENDTAB\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n";

 QPolygonF groundPoly = section.groundProfile;
 const double baseDepth = section.minGround - std::max(8.0, section.length * 0.025);
 groundPoly.append({section.length, baseDepth});
 groundPoly.append({0.0, baseDepth});
 writeDxfLwPolyline(s, groundPoly, "SEC_GROUND", true);

 for (const auto &bg : section.skyline) {
  QPolygonF rect{{bg.s0, bg.groundElev}, {bg.s1, bg.groundElev}, {bg.s1, bg.groundElev + bg.height}, {bg.s0, bg.groundElev + bg.height}};
  writeDxfLwPolyline(s, rect, "SEC_SKYLINE", true);
 }
 for (const auto &b : section.buildings) {
  const double y0 = b.groundElev + b.baseOffset, y1 = y0 + b.height;
  QPolygonF rect{{b.s0, y0}, {b.s1, y0}, {b.s1, y1}, {b.s0, y1}};
  writeDxfLwPolyline(s, rect, b.kind == "proposed" ? "SEC_PROPOSED" : "SEC_CUT_BUILDINGS", true);
 }
 for (const auto &w : section.waters) {
  QPolygonF rect{{w.s0, w.groundElev}, {w.s1, w.groundElev}, {w.s1, w.groundElev - 2.0}, {w.s0, w.groundElev - 2.0}};
  writeDxfLwPolyline(s, rect, "SEC_WATER", true);
 }
 for (const auto &r : section.roads) {
  QPolygonF line{{r.s0, r.groundElev + 0.15}, {r.s1, r.groundElev + 0.15}};
  writeDxfLwPolyline(s, line, "SEC_ROADS", false);
 }

 writeDxfText(s, "SEC_ANNOTATIONS", 0.0, section.maxTop + 8.0, 4.5,
              QString("SECTION A-A' | %1 | L=%2m").arg(siteName).arg(qRound(section.length)));
 for (const auto &c : section.callouts) {
  const double ty = (c.kind == "building") ? (c.elev + 2.0) : (baseDepth - 5.0);
  writeDxfText(s, "SEC_ANNOTATIONS", c.s, ty, 2.2, c.label);
 }
 s << "0\nENDSEC\n0\nEOF\n";
 s.flush();
 return out.commit();
}

// ============================================================================
// 2. Studio-Pro COLLADA (.DAE) — Semantic Named Nodes + Solid Z-Stack + DEM + Parapets + Trees/Cars/People
// ============================================================================
bool exportColladaDae(const Project &project,
                      const QVector<Layer> &layers,
                      const Palette &palette,
                      const QString &diagram,
                      const QString &filePath,
                      const PlotDesign *plot,
                      const MassingConfig *massing,
                      const QVector<ImportedModel3D> *models3d,
                      const TerrainGrid *dem) {
 const auto sc = buildStudio3DScene(project, layers, palette, diagram, plot, massing, dem, models3d, false);
 if (sc.nodes.isEmpty()) return false;
 QSaveFile out(filePath);
 if (!out.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
 QTextStream s(&out);
 s.setEncoding(QStringConverter::Utf8);
 s.setRealNumberNotation(QTextStream::FixedNotation);
 s.setRealNumberPrecision(4);

 s << "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
   << "<COLLADA xmlns=\"http://www.collada.org/2005/11/COLLADASchema\" version=\"1.4.1\">\n"
   << "  <asset>\n"
   << "    <contributor><authoring_tool>GroundAtlas Desktop 2.4.0 (Studio-Pro Pure C++)</authoring_tool></contributor>\n"
   << "    <unit name=\"meter\" meter=\"1\"/>\n"
   << "    <up_axis>Z_UP</up_axis>\n"
   << "  </asset>\n";

 s << "  <library_effects>\n";
 for (int mi = 0; mi < sc.materials.size(); ++mi) {
  const auto &m = sc.materials[mi];
  s << "    <effect id=\"mat_" << mi << "_fx\"><profile_COMMON><technique sid=\"common\"><lambert>"
    << "<diffuse><color>" << m.color.redF() << " " << m.color.greenF() << " " << m.color.blueF() << " " << m.color.alphaF() << "</color></diffuse>"
    << "</lambert></technique></profile_COMMON></effect>\n";
 }
 s << "  </library_effects>\n  <library_materials>\n";
 for (int mi = 0; mi < sc.materials.size(); ++mi) {
  s << "    <material id=\"mat_" << mi << "\" name=\"" << xmlEsc(sc.materials[mi].name) << "\"><instance_effect url=\"#mat_" << mi << "_fx\"/></material>\n";
 }
 s << "  </library_materials>\n  <library_geometries>\n";

 for (int ni = 0; ni < sc.nodes.size(); ++ni) {
  const auto &node = sc.nodes[ni];
  int totalV = 0;
  for (const auto &pr : node.prims) totalV += pr.verts.size();
  if (totalV < 3) continue;
  const QString gid = QString("geom_%1").arg(ni);
  s << "    <geometry id=\"" << gid << "\" name=\"" << xmlEsc(node.name) << "\"><mesh>\n";
  s << "      <source id=\"" << gid << "_pos\"><float_array id=\"" << gid << "_pos_arr\" count=\"" << (totalV * 3) << "\">";
  for (const auto &pr : node.prims) for (const auto &v : pr.verts) s << v.x << ' ' << v.y << ' ' << v.z << ' ';
  s << "</float_array><technique_common><accessor source=\"#" << gid << "_pos_arr\" count=\"" << totalV << "\" stride=\"3\">"
    << "<param name=\"X\" type=\"float\"/><param name=\"Y\" type=\"float\"/><param name=\"Z\" type=\"float\"/></accessor></technique_common></source>\n";

  s << "      <source id=\"" << gid << "_nrm\"><float_array id=\"" << gid << "_nrm_arr\" count=\"" << (totalV * 3) << "\">";
  for (const auto &pr : node.prims) for (const auto &v : pr.verts) s << v.nx << ' ' << v.ny << ' ' << v.nz << ' ';
  s << "</float_array><technique_common><accessor source=\"#" << gid << "_nrm_arr\" count=\"" << totalV << "\" stride=\"3\">"
    << "<param name=\"X\" type=\"float\"/><param name=\"Y\" type=\"float\"/><param name=\"Z\" type=\"float\"/></accessor></technique_common></source>\n";

  s << "      <vertices id=\"" << gid << "_verts\"><input semantic=\"POSITION\" source=\"#" << gid << "_pos\"/></vertices>\n";
  int vCursor = 0;
  for (const auto &pr : node.prims) {
   const int cnt = pr.verts.size();
   if (cnt < 3) continue;
   s << "      <triangles material=\"mat_" << pr.matIdx << "\" count=\"" << (cnt / 3) << "\">"
     << "<input semantic=\"VERTEX\" source=\"#" << gid << "_verts\" offset=\"0\"/>"
     << "<input semantic=\"NORMAL\" source=\"#" << gid << "_nrm\" offset=\"0\"/><p>";
   for (int k = 0; k < cnt; ++k) s << (vCursor + k) << ' ';
   s << "</p></triangles>\n";
   vCursor += cnt;
  }
  s << "    </mesh></geometry>\n";
 }
 s << "  </library_geometries>\n  <library_visual_scenes><visual_scene id=\"GroundAtlasScene\" name=\"" << xmlEsc(project.site.name) << "\">\n";
 for (int ni = 0; ni < sc.nodes.size(); ++ni) {
  const auto &node = sc.nodes[ni];
  int totalV = 0;
  for (const auto &pr : node.prims) totalV += pr.verts.size();
  if (totalV < 3) continue;
  s << "    <node id=\"" << xmlEsc(node.name) << "\" name=\"" << xmlEsc(node.name) << "\">"
    << "<instance_geometry url=\"#geom_" << ni << "\"><bind_material><technique_common>";
  for (const auto &pr : node.prims) {
   if (pr.verts.size() < 3) continue;
   s << "<instance_material symbol=\"mat_" << pr.matIdx << "\" target=\"#mat_" << pr.matIdx << "\"/>";
  }
  s << "</technique_common></bind_material></instance_geometry></node>\n";
 }
 s << "  </visual_scene></library_visual_scenes>\n  <scene><instance_visual_scene url=\"#GroundAtlasScene\"/></scene>\n</COLLADA>\n";
 s.flush();
 return out.commit();
}

// ============================================================================
// 3. Studio-Pro Binary glTF 2.0 (.GLB) — Multi-Node Semantic Hierarchy + True Physical PBR Materials
//    Ready for Blender, Lumion, D5 Render, Twinmotion, Unreal Engine & Rhino!
// ============================================================================
bool exportGlb(const Project &project,
               const QVector<Layer> &layers,
               const Palette &palette,
               const QString &diagram,
               const QString &filePath,
               const PlotDesign *plot,
               const MassingConfig *massing,
               const QVector<ImportedModel3D> *models3d,
               const TerrainGrid *dem) {
 const auto sc = buildStudio3DScene(project, layers, palette, diagram, plot, massing, dem, models3d, false);
 if (sc.nodes.isEmpty()) return false;

 QByteArray bin;
 QJsonArray bufferViews, accessors, materials, meshes, nodes, rootNodeIndices;

 for (const auto &m : sc.materials) {
  QJsonObject pbr{
   {"baseColorFactor", QJsonArray{m.color.redF(), m.color.greenF(), m.color.blueF(), m.color.alphaF()}},
   {"metallicFactor", double(m.metallic)},
   {"roughnessFactor", double(m.roughness)},
  };
  QJsonObject mat{{"name", m.name}, {"pbrMetallicRoughness", pbr}, {"doubleSided", true}};
  if (m.color.alphaF() < 0.99) mat["alphaMode"] = "BLEND";
  materials.append(mat);
 }

 for (const auto &node : sc.nodes) {
  QJsonArray prims;
  for (const auto &pr : node.prims) {
   const int vCount = pr.verts.size();
   if (vCount < 3) continue;

   // glTF uses Y-up right-handed coordinates: (x, y, z)_site -> (x, z, -y)_gltf
   const int posOffset = bin.size();
   float minP[3] = {1e30f, 1e30f, 1e30f}, maxP[3] = {-1e30f, -1e30f, -1e30f};
   QByteArray posBytes(vCount * 12, Qt::Uninitialized);
   QByteArray nrmBytes(vCount * 12, Qt::Uninitialized);
   for (int i = 0; i < vCount; ++i) {
    const auto &v = pr.verts[i];
    const float px = v.x, py = v.z, pz = -v.y;
    const float nx = v.nx, ny = v.nz, nz = -v.ny;
    minP[0] = std::min(minP[0], px); maxP[0] = std::max(maxP[0], px);
    minP[1] = std::min(minP[1], py); maxP[1] = std::max(maxP[1], py);
    minP[2] = std::min(minP[2], pz); maxP[2] = std::max(maxP[2], pz);
    std::memcpy(posBytes.data() + i * 12 + 0, &px, 4);
    std::memcpy(posBytes.data() + i * 12 + 4, &py, 4);
    std::memcpy(posBytes.data() + i * 12 + 8, &pz, 4);
    std::memcpy(nrmBytes.data() + i * 12 + 0, &nx, 4);
    std::memcpy(nrmBytes.data() + i * 12 + 4, &ny, 4);
    std::memcpy(nrmBytes.data() + i * 12 + 8, &nz, 4);
   }
   bin.append(posBytes);
   const int nrmOffset = bin.size();
   bin.append(nrmBytes);

   const int posBv = bufferViews.size();
   bufferViews.append(QJsonObject{{"buffer", 0}, {"byteOffset", posOffset}, {"byteLength", posBytes.size()}, {"target", 34962}});
   const int nrmBv = bufferViews.size();
   bufferViews.append(QJsonObject{{"buffer", 0}, {"byteOffset", nrmOffset}, {"byteLength", nrmBytes.size()}, {"target", 34962}});

   const int posAcc = accessors.size();
   accessors.append(QJsonObject{
    {"bufferView", posBv}, {"componentType", 5126}, {"count", vCount}, {"type", "VEC3"},
    {"min", QJsonArray{double(minP[0]), double(minP[1]), double(minP[2])}},
    {"max", QJsonArray{double(maxP[0]), double(maxP[1]), double(maxP[2])}},
   });
   const int nrmAcc = accessors.size();
   accessors.append(QJsonObject{{"bufferView", nrmBv}, {"componentType", 5126}, {"count", vCount}, {"type", "VEC3"}});

   prims.append(QJsonObject{
    {"attributes", QJsonObject{{"POSITION", posAcc}, {"NORMAL", nrmAcc}}},
    {"material", pr.matIdx},
    {"mode", 4},
   });
  }
  if (prims.isEmpty()) continue;
  const int mIdx = meshes.size();
  meshes.append(QJsonObject{{"name", node.name}, {"primitives", prims}});
  const int nIdx = nodes.size();
  nodes.append(QJsonObject{{"name", node.name}, {"mesh", mIdx}});
  rootNodeIndices.append(nIdx);
 }

 if (nodes.isEmpty()) return false;
 while (bin.size() % 4 != 0) bin.append('\0');

 QJsonObject gltf{
  {"asset", QJsonObject{{"version", "2.0"}, {"generator", "GroundAtlas Desktop 2.4.0 (Studio-Pro PBR)"}}},
  {"scene", 0},
  {"scenes", QJsonArray{QJsonObject{{"name", project.site.name}, {"nodes", rootNodeIndices}}}},
  {"nodes", nodes},
  {"meshes", meshes},
  {"materials", materials},
  {"accessors", accessors},
  {"bufferViews", bufferViews},
  {"buffers", QJsonArray{QJsonObject{{"byteLength", bin.size()}}}},
 };

 QByteArray jsonBytes = QJsonDocument(gltf).toJson(QJsonDocument::Compact);
 while (jsonBytes.size() % 4 != 0) jsonBytes.append(' ');

 const quint32 totalLen = 12 + 8 + quint32(jsonBytes.size()) + 8 + quint32(bin.size());
 QByteArray glb;
 glb.reserve(int(totalLen));
 auto appendU32 = [&](quint32 v) {
  char b[4];
  qToLittleEndian(v, reinterpret_cast<uchar *>(b));
  glb.append(b, 4);
 };
 appendU32(0x46546C67); // "glTF"
 appendU32(2);
 appendU32(totalLen);
 appendU32(quint32(jsonBytes.size()));
 appendU32(0x4E4F534A); // "JSON"
 glb.append(jsonBytes);
 appendU32(quint32(bin.size()));
 appendU32(0x004E4942); // "BIN\0"
 glb.append(bin);

 QSaveFile out(filePath);
 if (!out.open(QIODevice::WriteOnly)) return false;
 return out.write(glb) == glb.size() && out.commit();
}

// ============================================================================
// 4. Studio-Pro Wavefront .OBJ + Companion .MTL (Semantic Object Groups + PBR Materials)
//    Ready for Rhino, 3ds Max, Cinema 4D, Revit, ArchiCAD & Lumion!
// ============================================================================
bool exportObjWithMtl(const Project &project,
                      const QVector<Layer> &layers,
                      const Palette &palette,
                      const QString &diagram,
                      const QString &filePath,
                      const PlotDesign *plot,
                      const MassingConfig *massing,
                      const QVector<ImportedModel3D> *models3d,
                      const TerrainGrid *dem) {
 const auto sc = buildStudio3DScene(project, layers, palette, diagram, plot, massing, dem, models3d, false);
 if (sc.nodes.isEmpty()) return false;

 const QFileInfo fi(filePath);
 const QString mtlBase = fi.completeBaseName() + QStringLiteral(".mtl");
 const QString mtlPath = fi.dir().filePath(mtlBase);

 // Write companion .MTL file
 {
  QSaveFile mtlOut(mtlPath);
  if (mtlOut.open(QIODevice::WriteOnly | QIODevice::Text)) {
   QTextStream ms(&mtlOut);
   ms.setEncoding(QStringConverter::Utf8);
   ms.setRealNumberNotation(QTextStream::FixedNotation);
   ms.setRealNumberPrecision(4);
   ms << "# GroundAtlas Desktop 2.4.0 Material Library\n";
   for (const auto &m : sc.materials) {
    const double spec = std::clamp(1.0 - double(m.roughness), 0.05, 0.95);
    const double ns = std::clamp((1.0 - double(m.roughness)) * 220.0, 8.0, 220.0);
    ms << "\nnewmtl " << m.name << "\n"
       << "Kd " << m.color.redF() << ' ' << m.color.greenF() << ' ' << m.color.blueF() << "\n"
       << "Ks " << spec << ' ' << spec << ' ' << spec << "\n"
       << "Ns " << ns << "\n"
       << "d " << m.color.alphaF() << "\n"
       << "illum 2\n";
   }
   ms.flush();
   mtlOut.commit();
  }
 }

 QSaveFile out(filePath);
 if (!out.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
 QTextStream s(&out);
 s.setEncoding(QStringConverter::Utf8);
 s.setRealNumberNotation(QTextStream::FixedNotation);
 s.setRealNumberPrecision(4);
 s << "# GroundAtlas Desktop 2.4.0 — Studio-Pro Architectural 3D Export\n"
   << "# Units: Metres (1:1) | X East, Y North, Z Up\n"
   << "mtllib " << mtlBase << "\n";

 qint64 vIndex = 1;
 for (const auto &node : sc.nodes) {
  int totalV = 0;
  for (const auto &pr : node.prims) totalV += pr.verts.size();
  if (totalV < 3) continue;
  s << "\no " << node.name << "\n";
  for (const auto &pr : node.prims) {
   const int cnt = pr.verts.size();
   if (cnt < 3) continue;
   s << "g " << node.name << "_" << sc.materials[pr.matIdx].name << "\n"
     << "usemtl " << sc.materials[pr.matIdx].name << "\n";
   for (const auto &v : pr.verts) {
    s << "v " << v.x << ' ' << v.y << ' ' << v.z << "\n";
   }
   for (const auto &v : pr.verts) {
    s << "vn " << v.nx << ' ' << v.ny << ' ' << v.nz << "\n";
   }
   for (int i = 0; i + 2 < cnt; i += 3) {
    const qint64 a = vIndex + i, b = vIndex + i + 1, c = vIndex + i + 2;
    s << "f " << a << "//" << a << ' ' << b << "//" << b << ' ' << c << "//" << c << "\n";
   }
   vIndex += cnt;
  }
 }
 s.flush();
 return out.commit();
}

// ============================================================================
// 5. Studio-Pro 3D Print Binary .STL (Watertight Maquette Solid, Auto-Scaled to Print Bed mm, Z=0 Flush!)
// ============================================================================
bool exportStl(const Project &project,
               const QVector<Layer> &layers,
               const Palette &palette,
               const QString &diagram,
               const QString &filePath,
               const PlotDesign *plot,
               const MassingConfig *massing,
               const QVector<ImportedModel3D> *models3d,
               const TerrainGrid *dem,
               double printTargetMm) {
 const auto sc = buildStudio3DScene(project, layers, palette, diagram, plot, massing, dem, models3d, true);
 QVector<Vertex> allTris;
 for (const auto &node : sc.nodes) {
  for (const auto &pr : node.prims) allTris.append(pr.verts);
 }
 const quint32 triCount = quint32(allTris.size() / 3);
 if (triCount == 0) return false;

 // Compute exact bounds -> scale cleanly to printTargetMm (default 200 mm print bed) with flat base resting at Z = 0.0 mm!
 float minX = 1e30f, maxX = -1e30f, minY = 1e30f, maxY = -1e30f, minZ = 1e30f;
 for (const auto &v : allTris) {
  minX = std::min(minX, v.x); maxX = std::max(maxX, v.x);
  minY = std::min(minY, v.y); maxY = std::max(maxY, v.y);
  minZ = std::min(minZ, v.z);
 }
 const double spanXY = std::max(1.0, std::max(double(maxX - minX), double(maxY - minY)));
 const double scale = (printTargetMm > 10.0) ? (printTargetMm / spanXY) : 1.0;
 const double cx = double(minX + maxX) * 0.5;
 const double cy = double(minY + maxY) * 0.5;

 QByteArray stl;
 stl.reserve(84 + int(triCount) * 50);
 QByteArray header = QStringLiteral("GroundAtlas 2.4.0 Watertight Maquette STL (%1mm bed, 1:%2)")
  .arg(qRound(printTargetMm > 10.0 ? printTargetMm : spanXY * 1000.0))
  .arg(qRound(1000.0 / std::max(1e-6, scale))).toLatin1();
 header.resize(80, ' ');
 stl.append(header);
 char countBuf[4];
 qToLittleEndian(triCount, reinterpret_cast<uchar *>(countBuf));
 stl.append(countBuf, 4);

 auto xf = [&](const Vertex &v) -> QVector3D {
  return {float((double(v.x) - cx) * scale), float((double(v.y) - cy) * scale), float((double(v.z) - double(minZ)) * scale)};
 };
 for (quint32 i = 0; i < triCount; ++i) {
  const QVector3D a = xf(allTris[int(i * 3 + 0)]);
  const QVector3D b = xf(allTris[int(i * 3 + 1)]);
  const QVector3D d = xf(allTris[int(i * 3 + 2)]);
  QVector3D n = QVector3D::crossProduct(b - a, d - a);
  if (n.lengthSquared() > 1e-12f) n.normalize();
  const float vals[12] = {n.x(), n.y(), n.z(), a.x(), a.y(), a.z(), b.x(), b.y(), b.z(), d.x(), d.y(), d.z()};
  stl.append(reinterpret_cast<const char *>(vals), 48);
  const quint16 attr = 0;
  stl.append(reinterpret_cast<const char *>(&attr), 2);
 }

 QSaveFile out(filePath);
 if (!out.open(QIODevice::WriteOnly)) return false;
 return out.write(stl) == stl.size() && out.commit();
}

// ============================================================================
// 6. Studio-Pro Layered Vector .SVG (Named <g id="GA_..."> Layers for Adobe Illustrator / Figma / Inkscape!)
//    - Boolean-merged seamless roads (zero ugly overlapping X-crossings!)
//    - Soft architectural building drop shadows, North Arrow, Metric Scale Bar & Street Names
// ============================================================================
bool exportLayeredSvg(const Project &project,
                      const QVector<Layer> &layers,
                      const Palette &palette,
                      const QString &diagram,
                      const QString &filePath,
                      const PlotDesign *plot,
                      const MassingConfig *massing,
                      const TerrainGrid *dem,
                      bool english) {
 if (project.features.isEmpty()) return false;
 const auto ctx = analyzeSiteForExport(project, layers, palette, diagram, plot, dem);
 const QRectF b = ctx.boundary.boundingRect();
 if (b.width() < 1.0 || b.height() < 1.0) return false;

 QSaveFile out(filePath);
 if (!out.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
 QTextStream s(&out);
 s.setEncoding(QStringConverter::Utf8);
 s.setRealNumberNotation(QTextStream::FixedNotation);
 s.setRealNumberPrecision(2);

 constexpr double W = 1600.0, H = 1800.0;
 const QRectF mapRect(80.0, 140.0, W - 160.0, H - 300.0);
 const double sc = std::min(mapRect.width() / b.width(), mapRect.height() / b.height()) * 0.96;
 const QPointF mapCen = mapRect.center();
 const QPointF bCen = b.center();
 auto pt = [&](const QPointF &p) -> QPointF {
  return {mapCen.x() + (p.x() - bCen.x()) * sc, mapCen.y() - (p.y() - bCen.y()) * sc};
 };
 auto ringsToPathD = [&](const QVector<QPolygonF> &rings) -> QString {
  QString d;
  for (const auto &r : rings) {
   if (r.size() < 3) continue;
   const QPointF p0 = pt(r[0]);
   d += QStringLiteral("M%1 %2").arg(p0.x(), 0, 'f', 2).arg(p0.y(), 0, 'f', 2);
   for (int i = 1; i < r.size(); ++i) {
    const QPointF pi = pt(r[i]);
    d += QStringLiteral("L%1 %2").arg(pi.x(), 0, 'f', 2).arg(pi.y(), 0, 'f', 2);
   }
   d += QStringLiteral("Z ");
  }
  return d;
 };

 const QString paperHex = palette.paper.isValid() ? palette.paper.name() : QStringLiteral("#f8f7f4");
 const QString inkHex   = palette.ink.isValid() ? palette.ink.name() : QStringLiteral("#232629");
 const QString roadHex  = ctx.roadColor.name();
 const QString waterHex = ctx.waterColor.name();
 const QString greenHex = ctx.greenColor.name();

 s << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
   << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << W << "\" height=\"" << H
   << "\" viewBox=\"0 0 " << W << " " << H << "\">\n"
   << "  <title>" << xmlEsc(project.site.name) << " — GroundAtlas Layered Architectural Plan</title>\n"
   << "  <defs>\n"
   << "    <clipPath id=\"siteClip\"><path d=\"" << ringsToPathD({ctx.boundary}) << "\"/></clipPath>\n"
   << "  </defs>\n";

 // Layer 1: Background & Site Base
 s << "  <g id=\"GA_Background\">\n"
   << "    <rect x=\"0\" y=\"0\" width=\"" << W << "\" height=\"" << H << "\" fill=\"#ffffff\"/>\n"
   << "    <path d=\"" << ringsToPathD({ctx.boundary}) << "\" fill=\"" << paperHex << "\" stroke=\"" << inkHex << "\" stroke-width=\"1.6\"/>\n"
   << "  </g>\n";

 // Layer 2: Water (clipped with lake islands preserved via fill-rule="evenodd")
 s << "  <g id=\"GA_Water\" clip-path=\"url(#siteClip)\">\n";
 for (const auto &wp : ctx.waterPolys) {
  s << "    <path d=\"" << ringsToPathD(wp.rings) << "\" fill=\"" << waterHex << "\" fill-rule=\"evenodd\" stroke=\""
    << ctx.waterColor.darker(122).name() << "\" stroke-width=\"0.9\"/>\n";
 }
 s << "  </g>\n";

 // Layer 3: Parks & Green Planters (Boolean-cleaned!)
 s << "  <g id=\"GA_Green\" clip-path=\"url(#siteClip)\">\n";
 for (const auto &gp : ctx.greenPolysClean) {
  s << "    <path d=\"" << ringsToPathD(gp.rings) << "\" fill=\"" << greenHex << "\" fill-rule=\"evenodd\" stroke=\""
    << ctx.greenColor.darker(118).name() << "\" stroke-width=\"0.6\"/>\n";
 }
 s << "  </g>\n";

 // Layer 4: Merged Seamless Roads (ZERO overlapping X-intersections!)
 s << "  <g id=\"GA_Roads_Merged\" clip-path=\"url(#siteClip)\">\n";
 for (const auto &rp : ctx.roadPolys) {
  s << "    <path d=\"" << ringsToPathD(rp.rings) << "\" fill=\"" << roadHex << "\" fill-rule=\"evenodd\" stroke=\""
    << ctx.roadColor.darker(125).name() << "\" stroke-width=\"0.8\"/>\n";
 }
 s << "  </g>\n";

 // Layer 5: Elevated Bridges
 if (!ctx.bridgePolys.isEmpty()) {
  s << "  <g id=\"GA_Bridges\" clip-path=\"url(#siteClip)\">\n";
  for (const auto &bp : ctx.bridgePolys) {
   s << "    <path d=\"" << ringsToPathD(bp.rings) << "\" fill=\"" << ctx.roadColor.lighter(108).name()
     << "\" fill-rule=\"evenodd\" stroke=\"" << inkHex << "\" stroke-width=\"1.2\"/>\n";
  }
  s << "  </g>\n";
 }

 // Layer 6: Soft Architectural Building Drop Shadows
 s << "  <g id=\"GA_Building_Shadows\" clip-path=\"url(#siteClip)\" opacity=\"0.16\">\n";
 for (const auto &bItem : ctx.buildings) {
  if (bItem.insidePlot) continue;
  const double shiftM = std::clamp(bItem.height * 0.28, 1.0, 12.0);
  QVector<QPolygonF> shRings;
  for (const auto &r : bItem.rings) {
   QPolygonF sr;
   for (const auto &p : r) sr.append(p + QPointF(shiftM, -shiftM * 0.85));
   shRings.append(sr);
  }
  s << "    <path d=\"" << ringsToPathD(shRings) << "\" fill=\"#1d2228\" fill-rule=\"evenodd\"/>\n";
 }
 s << "  </g>\n";

 // Layer 7: Context Buildings (Known vs Estimated vs Demolish-in-Plot)
 s << "  <g id=\"GA_Buildings\" clip-path=\"url(#siteClip)\">\n";
 for (const auto &bItem : ctx.buildings) {
  if (bItem.insidePlot || bItem.estimated) continue;
  s << "    <path d=\"" << ringsToPathD(bItem.rings) << "\" fill=\"" << bItem.color.name()
    << "\" fill-rule=\"evenodd\" stroke=\"" << bItem.color.darker(145).name() << "\" stroke-width=\"0.7\"/>\n";
 }
 s << "  </g>\n  <g id=\"GA_Buildings_Estimated\" clip-path=\"url(#siteClip)\">\n";
 for (const auto &bItem : ctx.buildings) {
  if (bItem.insidePlot || !bItem.estimated) continue;
  s << "    <path d=\"" << ringsToPathD(bItem.rings) << "\" fill=\"" << bItem.color.lighter(106).name()
    << "\" fill-rule=\"evenodd\" stroke=\"" << bItem.color.darker(130).name() << "\" stroke-width=\"0.55\"/>\n";
 }
 s << "  </g>\n";
 if (ctx.hasActivePlot) {
  s << "  <g id=\"GA_Buildings_Demolish\" clip-path=\"url(#siteClip)\" opacity=\"0.65\">\n";
  for (const auto &bItem : ctx.buildings) {
   if (!bItem.insidePlot) continue;
   s << "    <path d=\"" << ringsToPathD(bItem.rings) << "\" fill=\"#d9c6c0\" fill-rule=\"evenodd\" stroke=\"#b91c1c\" stroke-dasharray=\"3,2\" stroke-width=\"0.7\"/>\n";
  }
  s << "  </g>\n";
 }

 // Layer 8: Pastel Trees (explicitly clipped to site boundary even for SVG viewers without clipPath support)
 s << "  <g id=\"GA_Trees\" clip-path=\"url(#siteClip)\">\n";
 static const char *kTreeCols[3] = {"#a8c6a1", "#c0d6ae", "#91b38f"};
 for (const auto &tp : ctx.treePoints) {
  if (!ctx.boundary.isEmpty() && !ctx.boundary.containsPoint(tp, Qt::OddEvenFill)) continue;
  const QPointF p = pt(tp);
  const uint32_t h = expSpatialHash(tp.x(), tp.y(), 11u);
  const double rPx = std::clamp(2.8 * sc, 2.2, 8.5);
  s << "    <circle cx=\"" << p.x() << "\" cy=\"" << p.y() << "\" r=\"" << rPx << "\" fill=\""
    << kTreeCols[int(h % 3u)] << "\" fill-opacity=\"0.86\" stroke=\"#6c8266\" stroke-width=\"0.55\"/>\n";
 }
 s << "  </g>\n";

 // Layer 9: Topographic DEM Contours
 const auto contours = extractDemContourSegments(project, dem, 44);
 if (!contours.isEmpty()) {
  s << "  <g id=\"GA_Contours\" clip-path=\"url(#siteClip)\" stroke=\"#8c7d6b\" stroke-width=\"0.6\" opacity=\"0.65\">\n";
  for (const auto &cs : contours) {
   if (!ctx.boundary.isEmpty() && (!ctx.boundary.containsPoint(cs.a, Qt::OddEvenFill) || !ctx.boundary.containsPoint(cs.b, Qt::OddEvenFill))) continue;
   const QPointF a = pt(cs.a), c = pt(cs.b);
   s << "    <line x1=\"" << a.x() << "\" y1=\"" << a.y() << "\" x2=\"" << c.x() << "\" y2=\"" << c.y() << "\"/>\n";
  }
  s << "  </g>\n";
 }

 // Layer 10: Design Plot & Proposed Massing
 if (ctx.hasActivePlot) {
  const QString pStroke = plot->strokeColor.isValid() ? plot->strokeColor.name() : QStringLiteral("#e11d48");
  s << "  <g id=\"GA_Plot_Proposed\">\n"
    << "    <path d=\"" << ringsToPathD({ctx.plotPoly}) << "\" fill=\"" << pStroke
    << "\" fill-opacity=\"0.14\" stroke=\"" << pStroke << "\" stroke-width=\"2.2\" stroke-dasharray=\"7,4\"/>\n";
  if (massing && massing->enabled) {
   const auto mm = evaluateMassing(*plot, *massing);
   if (mm.valid) {
    const QString mCol = massing->accentColor.isValid() ? massing->accentColor.name() : QStringLiteral("#d2643c");
    if (massing->podiumFloors > 0) {
     s << "    <path d=\"" << ringsToPathD({mm.podiumRing}) << "\" fill=\"" << mCol << "\" fill-opacity=\"0.78\" stroke=\"#5c2112\" stroke-width=\"1.2\"/>\n";
    }
    if (massing->towerFloors > 0) {
     s << "    <path d=\"" << ringsToPathD({mm.towerRing}) << "\" fill=\"" << massing->accentColor.lighter(118).name()
       << "\" fill-opacity=\"0.92\" stroke=\"#3f150a\" stroke-width=\"1.3\"/>\n";
    }
   }
  }
  s << "  </g>\n";
 }

 // Layer 11: Street Name Labels (editorial white halo, kept safely inside site interior)
 const double maxLabelDist = std::max(50.0, std::min(b.width(), b.height()) * 0.43);
 s << "  <g id=\"GA_Street_Labels\" clip-path=\"url(#siteClip)\" font-family=\"Segoe UI, Arial, sans-serif\" font-size=\"8.8\" font-weight=\"600\" fill=\"#2d3138\" stroke=\"#ffffff\" stroke-width=\"2.4\" stroke-linejoin=\"round\" paint-order=\"stroke\" text-anchor=\"middle\">\n";
 for (const auto &sl : ctx.streetLabels) {
  if (QLineF(b.center(), sl.pos).length() > maxLabelDist) continue;
  const QPointF p = pt(sl.pos);
  s << "    <text x=\"" << p.x() << "\" y=\"" << p.y() << "\" transform=\"rotate(" << (-sl.angleDeg)
    << " " << p.x() << " " << p.y() << ")\">" << xmlEsc(sl.text) << "</text>\n";
 }
 s << "  </g>\n";

 // Layer 12: Clean Architectural Titleblock, Scale Bar & North Arrow
 const double bar200Px = 200.0 * sc;
 const double bx = 80.0, by = H - 105.0;
 const double nx = W - 115.0, ny = 82.0;
 s << "  <g id=\"GA_Titleblock\" font-family=\"Segoe UI, Arial, sans-serif\">\n"
   << "    <text x=\"80\" y=\"68\" font-size=\"28\" font-weight=\"700\" fill=\"" << inkHex << "\">" << xmlEsc(project.site.name) << "</text>\n"
   << "    <text x=\"80\" y=\"96\" font-size=\"12\" letter-spacing=\"1.4\" fill=\"#666c73\">"
   << (english ? "GROUNDATLAS ARCHITECTURAL LAYERED VECTOR PLAN (EDITABLE IN ILLUSTRATOR / FIGMA)"
               : "GROUNDATLAS — BẢN VẼ VECTOR PHÂN LỚP (CHỈNH SỬA TRỰC TIẾP TRÊN ILLUSTRATOR / FIGMA)")
   << "</text>\n"
   << "    <text x=\"80\" y=\"116\" font-size=\"11\" fill=\"#80868e\">LAT " << QString::number(project.site.lat, 'f', 5)
   << " · LON " << QString::number(project.site.lon, 'f', 5) << " · " << ctx.buildings.size()
   << (english ? " buildings" : " công trình") << "</text>\n"
   // North arrow
   << "    <circle cx=\"" << nx << "\" cy=\"" << ny << "\" r=\"22\" fill=\"none\" stroke=\"" << inkHex << "\" stroke-width=\"1.4\"/>\n"
   << "    <polygon points=\"" << nx << "," << (ny - 20) << " " << (nx - 7) << "," << (ny + 7) << " "
   << nx << "," << (ny + 1) << " " << (nx + 7) << "," << (ny + 7) << "\" fill=\"" << inkHex << "\"/>\n"
   << "    <text x=\"" << nx << "\" y=\"" << (ny - 26) << "\" font-size=\"12\" font-weight=\"700\" text-anchor=\"middle\" fill=\"" << inkHex << "\">N</text>\n"
   // Graphic scale bar
   << "    <rect x=\"" << bx << "\" y=\"" << by << "\" width=\"" << (bar200Px * 0.25) << "\" height=\"7\" fill=\"" << inkHex << "\"/>\n"
   << "    <rect x=\"" << (bx + bar200Px * 0.25) << "\" y=\"" << by << "\" width=\"" << (bar200Px * 0.25) << "\" height=\"7\" fill=\"#ffffff\" stroke=\"" << inkHex << "\" stroke-width=\"1\"/>\n"
   << "    <rect x=\"" << (bx + bar200Px * 0.5) << "\" y=\"" << by << "\" width=\"" << (bar200Px * 0.5) << "\" height=\"7\" fill=\"" << inkHex << "\"/>\n"
   << "    <text x=\"" << bx << "\" y=\"" << (by + 22) << "\" font-size=\"11\" fill=\"" << inkHex << "\">0</text>\n"
   << "    <text x=\"" << (bx + bar200Px * 0.25) << "\" y=\"" << (by + 22) << "\" font-size=\"11\" text-anchor=\"middle\" fill=\"" << inkHex << "\">50</text>\n"
   << "    <text x=\"" << (bx + bar200Px * 0.5) << "\" y=\"" << (by + 22) << "\" font-size=\"11\" text-anchor=\"middle\" fill=\"" << inkHex << "\">100</text>\n"
   << "    <text x=\"" << (bx + bar200Px) << "\" y=\"" << (by + 22) << "\" font-size=\"11\" text-anchor=\"middle\" fill=\"" << inkHex << "\">200 m</text>\n"
   << "    <text x=\"80\" y=\"" << (H - 42) << "\" font-size=\"10\" fill=\"#80868e\">"
   << xmlEsc(project.source["attribution"].toString()) << "</text>\n"
   << "  </g>\n</svg>\n";

 s.flush();
 return out.commit();
}

bool openInSketchUpWithSkpSave(const QString &daePath, const QString &skpOutputPath, QString *errorOut) {
 const auto apps = detectDccApps();
 if (!apps.sketchup.found()) {
  if (errorOut) *errorOut = "SketchUp is not installed on this computer.";
  return false;
 }
 const QString tmpDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation) + "/groundatlas-su";
 QDir().mkpath(tmpDir);
 const QString rbFile = tmpDir + "/import_" + QUuid::createUuid().toString(QUuid::Id128) + ".rb";

 auto rbEsc = [](QString p) { return QDir::fromNativeSeparators(p).replace('"', "\\\""); };
 QFile f(rbFile);
 if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
  if (errorOut) *errorOut = "Could not create SketchUp Ruby bridge script.";
  return false;
 }
 QTextStream s(&f);
 s << "UI.start_timer(0.8, false) do\n"
   << "  begin\n"
   << "    model = Sketchup.active_model\n"
   << "    if model\n"
   << "      opts = model.options['UnitsOptions']\n"
   << "      if opts\n"
   << "        opts['LengthFormat'] = Length::Decimal\n"
   << "        opts['LengthUnit'] = Length::Meter\n"
   << "      end\n"
   << "      src = \"" << rbEsc(QFileInfo(daePath).absoluteFilePath()) << "\"\n"
   << "      ok = begin; model.import(src, show_summary: false); rescue ArgumentError; model.import(src, false); end\n"
   << "      if ok\n"
   << "        model.active_view.zoom_extents\n";
 if (!skpOutputPath.isEmpty()) {
  s << "        model.save(\"" << rbEsc(QFileInfo(skpOutputPath).absoluteFilePath()) << "\")\n";
 }
 s << "      end\n"
   << "    end\n"
   << "  rescue => e\n"
   << "    puts e.message\n"
   << "  end\n"
   << "end\n";
 f.close();

 const bool started = QProcess::startDetached(apps.sketchup.executable, {"-RubyStartup", QDir::toNativeSeparators(rbFile)});
 if (!started && errorOut) *errorOut = "Failed to launch " + apps.sketchup.name;
 return started;
}

// ============================================================================
// 7. Studio-Pro Blender (.BLEND) Bridge
//    - Organizes imported GLB objects into clean Architectural Collections
//    - Sets Physical Nishita Sky + AgX/Filmic Color Management + 3 Cameras (Aerial, Isometric, Top Plan)
// ============================================================================
bool convertGlbToBlendNative(const QString &glbPath, const QString &blendOutputPath, bool launchBlenderAfter, QString *errorOut) {
 const auto apps = detectDccApps();
 if (!apps.blender.found()) {
  if (errorOut) *errorOut = "Blender is not installed on this computer.";
  return false;
 }
 const QString tmpDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation) + "/groundatlas-blender";
 QDir().mkpath(tmpDir);
 const QString pyFile = tmpDir + "/to_blend_" + QUuid::createUuid().toString(QUuid::Id128) + ".py";

 QFile pf(pyFile);
 if (!pf.open(QIODevice::WriteOnly | QIODevice::Text)) {
  if (errorOut) *errorOut = "Could not create Blender conversion script.";
  return false;
 }
 pf.write(R"(import sys, os, math, bpy
from mathutils import Vector
args = sys.argv[sys.argv.index('--') + 1:]
inp, outp = os.path.abspath(args[0]), os.path.abspath(args[1])
bpy.ops.wm.read_factory_settings(use_empty=True)
sc = bpy.context.scene
sc.unit_settings.system = 'METRIC'
sc.unit_settings.scale_length = 1.0
sc.unit_settings.length_unit = 'METERS'
bpy.ops.import_scene.gltf(filepath=inp)

# Organize imported GroundAtlas nodes into clean Architectural Collections
def ensure_col(name):
    c = bpy.data.collections.get(name)
    if not c:
        c = bpy.data.collections.new(name)
        sc.collection.children.link(c)
    return c

col_infra = ensure_col('01_DiaHinh_HaTang')
col_bld   = ensure_col('02_CongTrinh')
col_ent   = ensure_col('03_CayXanh_TienIch')
col_prop  = ensure_col('04_PhuongAn_3D')
col_cam   = ensure_col('05_Cameras_Lights')

mn = Vector((1e18, 1e18, 1e18))
mx = Vector((-1e18, -1e18, -1e18))
cnt = 0
for o in list(sc.objects):
    if o.type != 'MESH': continue
    cnt += 1
    nm = o.name
    dst = col_infra
    if 'CongTrinh' in nm or 'GiaiToa' in nm: dst = col_bld
    elif 'CayXanh' in nm or 'XeCo' in nm or 'Nguoi' in nm: dst = col_ent
    elif 'PhuongAn' in nm or 'RanhKhuDat' in nm or 'MoHinh3D' in nm: dst = col_prop
    for old_c in list(o.users_collection):
        old_c.objects.unlink(o)
    dst.objects.link(o)
    for c in o.bound_box:
        w = o.matrix_world @ Vector(c)
        mn.x, mn.y, mn.z = min(mn.x, w.x), min(mn.y, w.y), min(mn.z, w.z)
        mx.x, mx.y, mx.z = max(mx.x, w.x), max(mx.y, w.y), max(mx.z, w.z)

center = (mn + mx) * 0.5 if cnt else Vector((0, 0, 0))
rad = max((mx - mn).length * 0.5, 60.0) if cnt else 150.0

# Physical Sky World Shader (Blender 3.x / 4.x / 5.x LTS compatible!) + Clean Color Management
world = bpy.data.worlds.new('GroundAtlas_PhysicalSky')
sc.world = world
try:
    if not getattr(world, 'use_nodes', True):
        world.use_nodes = True
except Exception:
    pass
nt = world.node_tree
nt.nodes.clear()
sky = nt.nodes.new('ShaderNodeTexSky')
avail_sky = [i.identifier for i in sky.bl_rna.properties['sky_type'].enum_items]
for st in ('MULTIPLE_SCATTERING', 'NISHITA', 'SINGLE_SCATTERING', 'HOSEK_WILKIE'):
    if st in avail_sky:
        sky.sky_type = st
        break
for prop, val in [('sun_elevation', math.radians(32.0)), ('sun_rotation', math.radians(135.0)), ('air_density', 1.1), ('dust_density', 0.8), ('sun_intensity', 0.85)]:
    if hasattr(sky, prop):
        try:
            setattr(sky, prop, val)
        except Exception:
            pass
bg = nt.nodes.new('ShaderNodeBackground')
bg.inputs['Strength'].default_value = 0.65
out_w = nt.nodes.new('ShaderNodeOutputWorld')
nt.links.new(sky.outputs['Color'], bg.inputs['Color'])
nt.links.new(bg.outputs['Background'], out_w.inputs['Surface'])

try:
    sc.view_settings.view_transform = 'AgX'
except Exception:
    try:
        sc.view_settings.view_transform = 'Filmic'
    except Exception:
        pass
sc.view_settings.exposure = -1.2

# Sun key light (for fast EEVEE preview)
sd = bpy.data.lights.new('GroundAtlas_Sun', type='SUN')
sd.energy = 2.8
sd.angle = math.radians(1.5)
so = bpy.data.objects.new('GroundAtlas_Sun', sd)
so.rotation_euler = (math.radians(52), math.radians(10), math.radians(-42))
col_cam.objects.link(so)

# 3 Ready-to-Render Architectural Cameras (Aerial 3/4, Isometric Ortho, Top Plan)
def add_cam(name, loc, tgt, ortho=False, ortho_scale=600.0, lens=35.0):
    cd = bpy.data.cameras.new(name)
    cd.type = 'ORTHO' if ortho else 'PERSP'
    if ortho: cd.ortho_scale = ortho_scale
    else: cd.lens = lens
    cd.clip_start = max(0.5, rad * 0.002)
    cd.clip_end = max(12000.0, rad * 30.0)
    co = bpy.data.objects.new(name, cd)
    co.location = loc
    co.rotation_euler = (tgt - loc).to_track_quat('-Z', 'Y').to_euler()
    col_cam.objects.link(co)
    return co

c1 = add_cam('01_Aerial_3_4', Vector((center.x - rad*1.15, center.y - rad*1.15, center.z + rad*0.85)), center, False, 0, 38.0)
add_cam('02_Isometric_Ortho', Vector((center.x - rad*1.5, center.y - rad*1.5, center.z + rad*1.22)), center, True, rad*2.2)
add_cam('03_Top_Plan', Vector((center.x, center.y - 0.01, center.z + rad*2.6)), center, True, rad*2.3)
sc.camera = c1

os.makedirs(os.path.dirname(outp), exist_ok=True)
bpy.ops.wm.save_as_mainfile(filepath=outp, compress=True)
)");
 pf.close();

 QProcess proc;
 proc.start(apps.blender.executable, {
  "--background", "--factory-startup", "--python", QDir::toNativeSeparators(pyFile),
  "--", QFileInfo(glbPath).absoluteFilePath(), QFileInfo(blendOutputPath).absoluteFilePath()
 });
 const bool finished = proc.waitForFinished(120000);
 QFile::remove(pyFile);
 if (!finished || proc.exitCode() != 0 || !QFileInfo::exists(blendOutputPath)) {
  if (errorOut) *errorOut = QString::fromUtf8(proc.readAllStandardError()).left(400);
  return false;
 }
 if (launchBlenderAfter) {
  QProcess::startDetached(apps.blender.executable, {QDir::toNativeSeparators(QFileInfo(blendOutputPath).absoluteFilePath())});
 }
 return true;
}

bool openInAutoCADNative(const QString &dxfPath, QString *errorOut) {
 const auto apps = detectDccApps();
 if (!apps.autocad.found()) {
  if (errorOut) *errorOut = "AutoCAD is not installed on this computer.";
  return false;
 }
 const QString absDxf = QDir::toNativeSeparators(QFileInfo(dxfPath).absoluteFilePath());
#ifdef Q_OS_MACOS
 const bool ok = apps.autocad.executable.endsWith(".app", Qt::CaseInsensitive)
  ? QProcess::startDetached(QStringLiteral("open"), {QStringLiteral("-a"), apps.autocad.executable, absDxf})
  : QProcess::startDetached(apps.autocad.executable, {absDxf});
#else
 const bool ok = QProcess::startDetached(apps.autocad.executable, {absDxf});
#endif
 if (!ok && errorOut) *errorOut = "Failed to launch " + apps.autocad.name;
 return ok;
}

} // namespace ga
