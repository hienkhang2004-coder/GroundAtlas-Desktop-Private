#include "skpexporter.h"
#include "exporter.h"
#include "sitegeometry.h"
#include "earcut.hpp"
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QHash>
#include <QLineF>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QTime>
#include <QTimeZone>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <vector>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <QLibrary>
#endif

namespace ga {
namespace {

constexpr double kInchesPerMetre = 39.37007874015748;

struct SUModelRef { void *ptr = nullptr; };
struct SUEntitiesRef { void *ptr = nullptr; };
struct SUFaceRef { void *ptr = nullptr; };
struct SUGroupRef { void *ptr = nullptr; };
struct SUComponentDefinitionRef { void *ptr = nullptr; };
struct SUComponentInstanceRef { void *ptr = nullptr; };
struct SUDrawingElementRef { void *ptr = nullptr; };
struct SULayerRef { void *ptr = nullptr; };
struct SUMaterialRef { void *ptr = nullptr; };
struct SUGeometryInputRef { void *ptr = nullptr; };
struct SULoopInputRef { void *ptr = nullptr; };
struct SUOptionsManagerRef { void *ptr = nullptr; };
struct SUOptionsProviderRef { void *ptr = nullptr; };
struct SUShadowInfoRef { void *ptr = nullptr; };
struct SULocationRef { void *ptr = nullptr; };
struct SURenderingOptionsRef { void *ptr = nullptr; };
struct SUCameraRef { void *ptr = nullptr; };
struct SUSceneRef { void *ptr = nullptr; };
struct SUEdgeRef { void *ptr = nullptr; };
struct SUTypedValueRef { void *ptr = nullptr; };
struct SUStringRef { void *ptr = nullptr; };
struct SUComponentBehavior {
 int snapto;
 bool cuts_opening;
 bool always_face_camera;
 bool shadows_face_sun;
 size_t no_scale_mask;
};

struct SUPoint2D { double x, y; };
struct SUPoint3D { double x, y, z; };
struct SUVector3D { double x, y, z; };
struct SUTransformation { double values[16]; };
struct SUColor { uint8_t red, green, blue, alpha; };
// Exact Trimble SketchUp C API layout (<SketchUpAPI/model/geometry_input.h>)
struct SUMaterialInput {
 size_t num_uv_coords;
 SUPoint2D uv_coords[4];
 size_t vertex_indices[4];
 SUMaterialRef material;
};

struct SketchUpWriteRuntime {
#ifdef Q_OS_WIN
 HMODULE hMod = nullptr;
#else
 QLibrary lib;
#endif
 bool ready = false;
 QString dllPath;

 void (*SUInitialize)() = nullptr;
 int (*SUModelCreate)(SUModelRef *) = nullptr;
 int (*SUModelRelease)(SUModelRef *) = nullptr;
 int (*SUModelGetEntities)(SUModelRef, SUEntitiesRef *) = nullptr;
 int (*SUModelAddLayers)(SUModelRef, size_t, const SULayerRef *) = nullptr;
 int (*SUModelAddMaterials)(SUModelRef, size_t, const SUMaterialRef *) = nullptr;
 int (*SUModelAddComponentDefinitions)(SUModelRef, size_t, const SUComponentDefinitionRef *) = nullptr;
 int (*SUModelLoadDefinition)(SUModelRef, const char *, SUComponentDefinitionRef *) = nullptr;
 int (*SUModelLoadDefinitionWithStatus)(SUModelRef, const char *, SUComponentDefinitionRef *, int *) = nullptr;
 int (*SUModelSaveToFile)(SUModelRef, const char *) = nullptr;
 int (*SUModelGetOptionsManager)(SUModelRef, SUOptionsManagerRef *) = nullptr;
 int (*SUOptionsManagerGetOptionsProviderByName)(SUOptionsManagerRef, const char *, SUOptionsProviderRef *) = nullptr;
 int (*SUOptionsProviderSetValue)(SUOptionsProviderRef, const char *, SUTypedValueRef) = nullptr;
 int (*SUModelGetShadowInfo)(SUModelRef, SUShadowInfoRef *) = nullptr;
 int (*SUShadowInfoSetValue)(SUShadowInfoRef, const char *, SUTypedValueRef) = nullptr;
 int (*SUModelGetLocation)(SUModelRef, SULocationRef *) = nullptr;
 int (*SULocationSetLatLong)(SULocationRef, double, double) = nullptr;
 int (*SULocationSetNorthAngle)(SULocationRef, double) = nullptr;
 int (*SUModelGetRenderingOptions)(SUModelRef, SURenderingOptionsRef *) = nullptr;
 int (*SURenderingOptionsSetValue)(SURenderingOptionsRef, const char *, SUTypedValueRef) = nullptr;
 int (*SUModelGetCamera)(SUModelRef, SUCameraRef *) = nullptr;
 int (*SUModelAddScenes)(SUModelRef, size_t, const SUSceneRef *) = nullptr;
 int (*SUCameraCreate)(SUCameraRef *) = nullptr;
 int (*SUCameraRelease)(SUCameraRef *) = nullptr;
 int (*SUCameraSetOrientation)(SUCameraRef, const SUPoint3D *, const SUPoint3D *, const SUVector3D *) = nullptr;
 int (*SUCameraSetPerspective)(SUCameraRef, bool) = nullptr;
 int (*SUCameraSetPerspectiveFrustumFOV)(SUCameraRef, double) = nullptr;
 int (*SUCameraSetOrthographicFrustumHeight)(SUCameraRef, double) = nullptr;
 int (*SUSceneCreate)(SUSceneRef *) = nullptr;
 int (*SUSceneSetName)(SUSceneRef, const char *) = nullptr;
 int (*SUSceneSetCamera)(SUSceneRef, SUCameraRef) = nullptr;
 int (*SUSceneSetUseCamera)(SUSceneRef, bool) = nullptr;
 int (*SUSceneSetUseShadowInfo)(SUSceneRef, bool) = nullptr;
 int (*SUSceneSetUseAxes)(SUSceneRef, bool) = nullptr;
 int (*SUSceneSetSketchAxesDisplayed)(SUSceneRef, bool) = nullptr;
 int (*SUSceneSetUseHiddenLayers)(SUSceneRef, bool) = nullptr;
 int (*SUSceneAddLayer)(SUSceneRef, SULayerRef) = nullptr;
 int (*SUSceneActivate)(SUSceneRef) = nullptr;
 int (*SUTypedValueCreate)(SUTypedValueRef *) = nullptr;
 int (*SUTypedValueSetInt32)(SUTypedValueRef, int32_t) = nullptr;
 int (*SUTypedValueSetDouble)(SUTypedValueRef, double) = nullptr;
 int (*SUTypedValueSetBool)(SUTypedValueRef, bool) = nullptr;
 int (*SUTypedValueSetString)(SUTypedValueRef, const char *) = nullptr;
 int (*SUTypedValueSetTime)(SUTypedValueRef, int64_t) = nullptr;
 int (*SUTypedValueSetColor)(SUTypedValueRef, const SUColor *) = nullptr;
 int (*SUTypedValueRelease)(SUTypedValueRef *) = nullptr;

 int (*SULayerCreate)(SULayerRef *) = nullptr;
 int (*SULayerSetName)(SULayerRef, const char *) = nullptr;

 int (*SUMaterialCreate)(SUMaterialRef *) = nullptr;
 int (*SUMaterialSetName)(SUMaterialRef, const char *) = nullptr;
 int (*SUMaterialSetColor)(SUMaterialRef, const SUColor *) = nullptr;
 int (*SUMaterialGetColor)(SUMaterialRef, SUColor *) = nullptr;
 int (*SUMaterialSetOpacity)(SUMaterialRef, double) = nullptr;

 int (*SUGroupCreate)(SUGroupRef *) = nullptr;
 int (*SUGroupSetName)(SUGroupRef, const char *) = nullptr;
 int (*SUGroupGetEntities)(SUGroupRef, SUEntitiesRef *) = nullptr;
 SUDrawingElementRef (*SUGroupToDrawingElement)(SUGroupRef) = nullptr;
 int (*SUEntitiesAddGroup)(SUEntitiesRef, SUGroupRef) = nullptr;
 int (*SUEntitiesGetNumFaces)(SUEntitiesRef, size_t *) = nullptr;
 int (*SUEntitiesGetFaces)(SUEntitiesRef, size_t, SUFaceRef *, size_t *) = nullptr;
 int (*SUEntitiesGetNumGroups)(SUEntitiesRef, size_t *) = nullptr;
 int (*SUEntitiesGetGroups)(SUEntitiesRef, size_t, SUGroupRef *, size_t *) = nullptr;
 int (*SUEntitiesGetNumInstances)(SUEntitiesRef, size_t *) = nullptr;
 int (*SUEntitiesGetInstances)(SUEntitiesRef, size_t, SUComponentInstanceRef *, size_t *) = nullptr;
 int (*SUFaceGetFrontMaterial)(SUFaceRef, SUMaterialRef *) = nullptr;
 int (*SUFaceSetFrontMaterial)(SUFaceRef, SUMaterialRef) = nullptr;
 int (*SUFaceSetBackMaterial)(SUFaceRef, SUMaterialRef) = nullptr;

 int (*SUComponentDefinitionCreate)(SUComponentDefinitionRef *) = nullptr;
 int (*SUComponentDefinitionSetName)(SUComponentDefinitionRef, const char *) = nullptr;
 int (*SUComponentDefinitionGetEntities)(SUComponentDefinitionRef, SUEntitiesRef *) = nullptr;
 int (*SUComponentDefinitionGetBehavior)(SUComponentDefinitionRef, SUComponentBehavior *) = nullptr;
 int (*SUComponentDefinitionCreateInstance)(SUComponentDefinitionRef, SUComponentInstanceRef *) = nullptr;
 int (*SUComponentInstanceGetDefinition)(SUComponentInstanceRef, SUComponentDefinitionRef *) = nullptr;
 int (*SUComponentInstanceSetTransform)(SUComponentInstanceRef, const SUTransformation *) = nullptr;
 SUDrawingElementRef (*SUComponentInstanceToDrawingElement)(SUComponentInstanceRef) = nullptr;
 int (*SUEntitiesAddInstance)(SUEntitiesRef, SUComponentInstanceRef, const SUStringRef *) = nullptr;
 int (*SUDrawingElementSetLayer)(SUDrawingElementRef, SULayerRef) = nullptr;
 int (*SUDrawingElementSetMaterial)(SUDrawingElementRef, SUMaterialRef) = nullptr;

 int (*SUGeometryInputCreate)(SUGeometryInputRef *) = nullptr;
 int (*SUGeometryInputRelease)(SUGeometryInputRef *) = nullptr;
 int (*SUGeometryInputSetVertices)(SUGeometryInputRef, size_t, const SUPoint3D *) = nullptr;
 int (*SUGeometryInputAddEdge)(SUGeometryInputRef, size_t, size_t, size_t *) = nullptr;
 int (*SUGeometryInputAddFace)(SUGeometryInputRef, SULoopInputRef *, size_t *) = nullptr;
 int (*SUGeometryInputFaceAddInnerLoop)(SUGeometryInputRef, size_t, SULoopInputRef *) = nullptr;
 int (*SUGeometryInputFaceSetFrontMaterial)(SUGeometryInputRef, size_t, const SUMaterialInput *) = nullptr;
 int (*SUGeometryInputFaceSetBackMaterial)(SUGeometryInputRef, size_t, const SUMaterialInput *) = nullptr;
 int (*SUGeometryInputEdgeSetSoft)(SUGeometryInputRef, size_t, bool) = nullptr;
 int (*SUGeometryInputEdgeSetSmooth)(SUGeometryInputRef, size_t, bool) = nullptr;
 int (*SUEntitiesFill)(SUEntitiesRef, SUGeometryInputRef, bool) = nullptr;
 int (*SUEdgeCreate)(SUEdgeRef *, const SUPoint3D *, const SUPoint3D *) = nullptr;
 int (*SUEntitiesAddEdges)(SUEntitiesRef, size_t, const SUEdgeRef *) = nullptr;

 int (*SULoopInputCreate)(SULoopInputRef *) = nullptr;
 int (*SULoopInputRelease)(SULoopInputRef *) = nullptr;
 int (*SULoopInputAddVertexIndex)(SULoopInputRef, size_t) = nullptr;
 int (*SULoopInputEdgeSetSoft)(SULoopInputRef, size_t, bool) = nullptr;
 int (*SULoopInputEdgeSetSmooth)(SULoopInputRef, size_t, bool) = nullptr;

 static SketchUpWriteRuntime &instance() {
  static SketchUpWriteRuntime api;
  if (!api.ready) api.init();
  return api;
 }

 bool init() {
  if (ready) return true;
  dllPath = findSketchUpApiDll();
  if (dllPath.isEmpty()) return false;
#ifdef Q_OS_WIN
  const std::wstring wpath = dllPath.toStdWString();
  hMod = LoadLibraryExW(wpath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
  if (!hMod) return false;
  auto sym = [&](const char *name) -> void * { return reinterpret_cast<void *>(GetProcAddress(hMod, name)); };
#else
  lib.setFileName(dllPath);
  if (!lib.load()) return false;
  auto sym = [&](const char *name) -> void * { return reinterpret_cast<void *>(lib.resolve(name)); };
#endif
#define LOAD_SU(fn) fn = reinterpret_cast<decltype(fn)>(sym(#fn))
  LOAD_SU(SUInitialize);
  LOAD_SU(SUModelCreate);
  LOAD_SU(SUModelRelease);
  LOAD_SU(SUModelGetEntities);
  LOAD_SU(SUModelAddLayers);
  LOAD_SU(SUModelAddMaterials);
  LOAD_SU(SUModelAddComponentDefinitions);
  LOAD_SU(SUModelLoadDefinition);
  LOAD_SU(SUModelLoadDefinitionWithStatus);
  LOAD_SU(SUModelSaveToFile);
  LOAD_SU(SUModelGetOptionsManager);
  LOAD_SU(SUOptionsManagerGetOptionsProviderByName);
  LOAD_SU(SUOptionsProviderSetValue);
  LOAD_SU(SUModelGetShadowInfo);
  LOAD_SU(SUShadowInfoSetValue);
  LOAD_SU(SUModelGetLocation);
  LOAD_SU(SULocationSetLatLong);
  LOAD_SU(SULocationSetNorthAngle);
  LOAD_SU(SUModelGetRenderingOptions);
  LOAD_SU(SURenderingOptionsSetValue);
  LOAD_SU(SUModelGetCamera);
  LOAD_SU(SUModelAddScenes);
  LOAD_SU(SUCameraCreate);
  LOAD_SU(SUCameraRelease);
  LOAD_SU(SUCameraSetOrientation);
  LOAD_SU(SUCameraSetPerspective);
  LOAD_SU(SUCameraSetPerspectiveFrustumFOV);
  LOAD_SU(SUCameraSetOrthographicFrustumHeight);
  LOAD_SU(SUSceneCreate);
  LOAD_SU(SUSceneSetName);
  LOAD_SU(SUSceneSetCamera);
  LOAD_SU(SUSceneSetUseCamera);
  LOAD_SU(SUSceneSetUseShadowInfo);
  LOAD_SU(SUSceneSetUseAxes);
  LOAD_SU(SUSceneSetSketchAxesDisplayed);
  LOAD_SU(SUSceneSetUseHiddenLayers);
  LOAD_SU(SUSceneAddLayer);
  LOAD_SU(SUSceneActivate);
  LOAD_SU(SUTypedValueCreate);
  LOAD_SU(SUTypedValueSetInt32);
  LOAD_SU(SUTypedValueSetDouble);
  LOAD_SU(SUTypedValueSetBool);
  LOAD_SU(SUTypedValueSetString);
  LOAD_SU(SUTypedValueSetTime);
  LOAD_SU(SUTypedValueSetColor);
  LOAD_SU(SUTypedValueRelease);
  LOAD_SU(SULayerCreate);
  LOAD_SU(SULayerSetName);
  LOAD_SU(SUMaterialCreate);
  LOAD_SU(SUMaterialSetName);
  LOAD_SU(SUMaterialSetColor);
  LOAD_SU(SUMaterialGetColor);
  LOAD_SU(SUMaterialSetOpacity);
  LOAD_SU(SUGroupCreate);
  LOAD_SU(SUGroupSetName);
  LOAD_SU(SUGroupGetEntities);
  LOAD_SU(SUGroupToDrawingElement);
  LOAD_SU(SUEntitiesAddGroup);
  LOAD_SU(SUEntitiesGetNumFaces);
  LOAD_SU(SUEntitiesGetFaces);
  LOAD_SU(SUEntitiesGetNumGroups);
  LOAD_SU(SUEntitiesGetGroups);
  LOAD_SU(SUEntitiesGetNumInstances);
  LOAD_SU(SUEntitiesGetInstances);
  LOAD_SU(SUFaceGetFrontMaterial);
  LOAD_SU(SUFaceSetFrontMaterial);
  LOAD_SU(SUFaceSetBackMaterial);
  LOAD_SU(SUComponentDefinitionCreate);
  LOAD_SU(SUComponentDefinitionSetName);
  LOAD_SU(SUComponentDefinitionGetEntities);
  LOAD_SU(SUComponentDefinitionGetBehavior);
  LOAD_SU(SUComponentDefinitionCreateInstance);
  LOAD_SU(SUComponentInstanceGetDefinition);
  LOAD_SU(SUComponentInstanceSetTransform);
  LOAD_SU(SUComponentInstanceToDrawingElement);
  LOAD_SU(SUEntitiesAddInstance);
  LOAD_SU(SUDrawingElementSetLayer);
  LOAD_SU(SUDrawingElementSetMaterial);
  LOAD_SU(SUGeometryInputCreate);
  LOAD_SU(SUGeometryInputRelease);
  LOAD_SU(SUGeometryInputSetVertices);
  LOAD_SU(SUGeometryInputAddEdge);
  LOAD_SU(SUGeometryInputAddFace);
  LOAD_SU(SUGeometryInputFaceAddInnerLoop);
  LOAD_SU(SUGeometryInputFaceSetFrontMaterial);
  LOAD_SU(SUGeometryInputFaceSetBackMaterial);
  LOAD_SU(SUGeometryInputEdgeSetSoft);
  LOAD_SU(SUGeometryInputEdgeSetSmooth);
  LOAD_SU(SUEntitiesFill);
  LOAD_SU(SUEdgeCreate);
  LOAD_SU(SUEntitiesAddEdges);
  LOAD_SU(SULoopInputCreate);
  LOAD_SU(SULoopInputRelease);
  LOAD_SU(SULoopInputAddVertexIndex);
  LOAD_SU(SULoopInputEdgeSetSoft);
  LOAD_SU(SULoopInputEdgeSetSmooth);
#undef LOAD_SU

  if (!SUInitialize || !SUModelCreate || !SUModelRelease || !SUModelGetEntities || !SUModelSaveToFile ||
      !SUGeometryInputCreate || !SUGeometryInputRelease || !SUGeometryInputSetVertices ||
      !SUGeometryInputAddFace || !SUEntitiesFill || !SULoopInputCreate || !SULoopInputRelease ||
      !SULoopInputAddVertexIndex || !SUGroupCreate || !SUGroupGetEntities || !SUEntitiesAddGroup) {
   return false;
  }
  SUInitialize();
  ready = true;
  return true;
 }
};

QPolygonF cleanPolygonRing(const QPolygonF &ring) {
 QPolygonF out;
 out.reserve(ring.size());
 for (const auto &pt : ring) {
  if (!std::isfinite(pt.x()) || !std::isfinite(pt.y())) continue;
  if (!out.isEmpty() && QLineF(out.last(), pt).length() < 0.03) continue;
  out.append(pt);
 }
 while (out.size() >= 2 && QLineF(out.first(), out.last()).length() < 0.03) {
  out.removeLast();
 }
 return out;
}

SUPoint3D toSuPoint(double xM, double yM, double zM) {
 return {xM * kInchesPerMetre, yM * kInchesPerMetre, zM * kInchesPerMetre};
}

SUTransformation makeSuTransform(double xM, double yM, double zM, double yawDeg, double scale) {
 const double rad = yawDeg * M_PI / 180.0;
 const double c = std::cos(rad) * scale;
 const double s = std::sin(rad) * scale;
 SUTransformation t{};
 t.values[0] = c;
 t.values[1] = s;
 t.values[2] = 0.0;
 t.values[3] = 0.0;
 t.values[4] = -s;
 t.values[5] = c;
 t.values[6] = 0.0;
 t.values[7] = 0.0;
 t.values[8] = 0.0;
 t.values[9] = 0.0;
 t.values[10] = scale;
 t.values[11] = 0.0;
 t.values[12] = xM * kInchesPerMetre;
 t.values[13] = yM * kInchesPerMetre;
 t.values[14] = zM * kInchesPerMetre;
 t.values[15] = 1.0;
 return t;
}

uint32_t spatialHash(double x, double y, uint32_t salt = 0) {
 const uint32_t hx = uint32_t(std::abs(int(qRound(x * 13.0)))) * 73856093u;
 const uint32_t hy = uint32_t(std::abs(int(qRound(y * 17.0)))) * 19349663u;
 uint32_t h = hx ^ hy ^ (salt * 83492791u);
 h ^= (h >> 16);
 h *= 0x7feb352du;
 h ^= (h >> 15);
 return h;
}

QStringList scanSkpLibraryFiles(const QString &path, int maxFiles = 24) {
 const QString trimmed = path.trimmed();
 if (trimmed.isEmpty()) return {};
 const QFileInfo fi(trimmed);
 if (!fi.exists()) return {};
 if (fi.isFile()) {
  return fi.suffix().compare(QStringLiteral("skp"), Qt::CaseInsensitive) == 0 ? QStringList{fi.absoluteFilePath()} : QStringList{};
 }
 QStringList found;
 QDirIterator it(fi.absoluteFilePath(), QStringList{QStringLiteral("*.skp")}, QDir::Files, QDirIterator::Subdirectories);
 while (it.hasNext() && found.size() < maxFiles) {
  found.append(it.next());
 }
 found.sort(Qt::CaseInsensitive);
 return found;
}

// Convert a 2D QPainterPath (output of boolean union/difference/intersection) into clean outer+hole ring groups!
struct CleanPoly2D {
 QVector<QPolygonF> rings; // [0] = outer, [1..] = holes
};

QVector<CleanPoly2D> painterPathToPolygons(const QPainterPath &path, double simplifyTolM = 0.16) {
 const auto rawPolys = path.toSubpathPolygons();
 QVector<QPolygonF> cleaned;
 QVector<double> absAreas;
 cleaned.reserve(rawPolys.size());
 absAreas.reserve(rawPolys.size());
 for (const auto &rp : rawPolys) {
  QPolygonF r = cleanPolygonRing(rp);
  if (r.size() > 6 && simplifyTolM > 0.01) {
   QPolygonF closed = r;
   closed.append(r.first());
   QPolygonF simp = simplifyPolyline(closed, simplifyTolM);
   if (simp.size() >= 4 && QLineF(simp.first(), simp.last()).length() < 0.05) simp.removeLast();
   r = cleanPolygonRing(simp);
  }
  if (r.size() < 3) continue;
  const double aa = std::abs(ringArea(r));
  if (aa < 0.25) continue;
  cleaned.append(std::move(r));
  absAreas.append(aa);
 }
 // Compute containment nesting depth (even = outer land/road shell, odd = inner block/courtyard hole)
 const int n = cleaned.size();
 QVector<int> depth(n, 0);
 QVector<int> parent(n, -1);
 QVector<QRectF> bboxes(n);
 for (int i = 0; i < n; ++i) bboxes[i] = cleaned[i].boundingRect();

 for (int i = 0; i < n; ++i) {
  double bestParentArea = 1e30;
  for (int j = 0; j < n; ++j) {
   if (i == j || absAreas[j] <= absAreas[i]) continue;
   if (!bboxes[j].contains(cleaned[i][0])) continue;
   if (cleaned[j].containsPoint(cleaned[i][0], Qt::OddEvenFill)) {
    ++depth[i];
    if (absAreas[j] < bestParentArea) {
     bestParentArea = absAreas[j];
     parent[i] = j;
    }
   }
  }
 }

 QVector<CleanPoly2D> out;
 QHash<int, int> outIndex;
 for (int i = 0; i < n; ++i) {
  if (depth[i] % 2 == 0) {
   outIndex.insert(i, out.size());
   out.append({{cleaned[i]}});
  }
 }
 for (int i = 0; i < n; ++i) {
  if (depth[i] % 2 == 1 && parent[i] >= 0 && outIndex.contains(parent[i])) {
   out[outIndex.value(parent[i])].rings.append(cleaned[i]);
  }
 }
 return out;
}

void addRoadStrokeToPath(QPainterPath &accum, const QPolygonF &polyline, double widthM) {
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

bool segmentsIntersect2D(const QPointF &a, const QPointF &b, const QPointF &c, const QPointF &d) {
 auto cross = [](const QPointF &u, const QPointF &v, const QPointF &w) {
  return (v.x() - u.x()) * (w.y() - u.y()) - (v.y() - u.y()) * (w.x() - u.x());
 };
 const double d1 = cross(a, b, c), d2 = cross(a, b, d);
 const double d3 = cross(c, d, a), d4 = cross(c, d, b);
 if (((d1 > 1e-6 && d2 < -1e-6) || (d1 < -1e-6 && d2 > 1e-6)) &&
     ((d3 > 1e-6 && d4 < -1e-6) || (d3 < -1e-6 && d4 > 1e-6))) {
  return true;
 }
 return false;
}

QPolygonF removeCollinearVertices(const QPolygonF &ring) {
 QPolygonF src = cleanPolygonRing(ring);
 if (src.size() <= 3) return src;
 QPolygonF out;
 out.reserve(src.size());
 const int n = src.size();
 for (int i = 0; i < n; ++i) {
  const QPointF prev = src[(i + n - 1) % n];
  const QPointF curr = src[i];
  const QPointF next = src[(i + 1) % n];
  const QPointF e1 = curr - prev;
  const QPointF e2 = next - curr;
  const double l1 = std::hypot(e1.x(), e1.y());
  const double l2 = std::hypot(e2.x(), e2.y());
  if (l1 < 0.08 || l2 < 0.08) continue;
  const double cosA = (e1.x() * e2.x() + e1.y() * e2.y()) / (l1 * l2);
  if (cosA > 0.9985) continue; // Nearly straight (< ~3 deg turn)
  out.append(curr);
 }
 return out.size() >= 3 ? out : src;
}

// Compute a strictly validated inward mitered offset polygon (used for building roof parapets).
// Returns an empty polygon if the footprint is too narrow/complex, allowing seamless fallback to a clean flat roof.
QPolygonF safeParapetInset(const QPolygonF &ccwOuter, double insetM) {
 const int n = ccwOuter.size();
 if (n < 3 || n > 40 || insetM <= 0.05) return {};
 const double outerArea = ringArea(ccwOuter);
 if (outerArea < 36.0) return {};

 QPolygonF inner;
 inner.reserve(n);
 for (int i = 0; i < n; ++i) {
  const QPointF prev = ccwOuter[(i + n - 1) % n];
  const QPointF curr = ccwOuter[i];
  const QPointF next = ccwOuter[(i + 1) % n];
  const QPointF e1 = curr - prev;
  const QPointF e2 = next - curr;
  const double l1 = std::hypot(e1.x(), e1.y());
  const double l2 = std::hypot(e2.x(), e2.y());
  if (l1 < 0.15 || l2 < 0.15) return {};
  // CCW inward unit normals: (-ey/l, ex/l)
  const QPointF n1(-e1.y() / l1, e1.x() / l1);
  const QPointF n2(-e2.y() / l2, e2.x() / l2);
  QPointF bis = n1 + n2;
  const double bLen = std::hypot(bis.x(), bis.y());
  if (bLen < 1e-4) {
   inner.append(curr + n1 * insetM);
  } else {
   bis /= bLen;
   const double denom = bis.x() * n1.x() + bis.y() * n1.y();
   if (denom < 0.30) return {}; // Ultra-sharp acute spike; stay flat roof
   const double miter = std::min(insetM / denom, insetM * 2.0);
   inner.append(curr + bis * miter);
  }
 }

 const double innerArea = ringArea(inner);
 if (innerArea <= outerArea * 0.22 || innerArea >= outerArea * 0.96) return {};

 // Validate every edge kept its orientation, stayed >= 0.25m, and every vertex sits strictly inside outer
 for (int i = 0; i < n; ++i) {
  if (!ccwOuter.containsPoint(inner[i], Qt::OddEvenFill)) return {};
  const QPointF oe = ccwOuter[(i + 1) % n] - ccwOuter[i];
  const QPointF ie = inner[(i + 1) % n] - inner[i];
  const double iLen = std::hypot(ie.x(), ie.y());
  if (iLen < 0.25) return {};
  if (oe.x() * ie.x() + oe.y() * ie.y() <= 0.0) return {};
 }

 // Check zero self-intersection among non-adjacent segments
 for (int i = 0; i < n; ++i) {
  const QPointF a = inner[i], b = inner[(i + 1) % n];
  for (int j = i + 2; j < n; ++j) {
   if (i == 0 && j == n - 1) continue;
   if (segmentsIntersect2D(a, b, inner[j], inner[(j + 1) % n])) return {};
  }
 }
 return inner;
}

// Tiny inward micro-inset (e.g. 1.5 cm) to separate adjacent rowhouse party walls and eliminate coplanar Z-fighting.
// Falls back cleanly to original ring if polygon is tiny or degenerate.
QPolygonF safeMicroInset(const QPolygonF &ring, double insetM = 0.015) {
 QPolygonF clean = cleanPolygonRing(ring);
 const int n = clean.size();
 if (n < 3 || n > 64 || insetM <= 1e-4) return ring;
 const double signedA = ringArea(clean);
 const double absA = std::abs(signedA);
 if (absA < 10.0) return ring;
 const bool ccw = (signedA > 0.0);
 QPolygonF work = clean;
 if (!ccw) std::reverse(work.begin(), work.end());

 QPolygonF out;
 out.reserve(n);
 for (int i = 0; i < n; ++i) {
  const QPointF prev = work[(i + n - 1) % n];
  const QPointF curr = work[i];
  const QPointF next = work[(i + 1) % n];
  const QPointF e1 = curr - prev;
  const QPointF e2 = next - curr;
  const double l1 = std::hypot(e1.x(), e1.y());
  const double l2 = std::hypot(e2.x(), e2.y());
  if (l1 < 0.06 || l2 < 0.06) return ring;
  const QPointF n1(-e1.y() / l1, e1.x() / l1);
  const QPointF n2(-e2.y() / l2, e2.x() / l2);
  QPointF bis = n1 + n2;
  const double bLen = std::hypot(bis.x(), bis.y());
  if (bLen < 1e-4) {
   out.append(curr + n1 * insetM);
  } else {
   bis /= bLen;
   const double denom = std::max(0.40, bis.x() * n1.x() + bis.y() * n1.y());
   const double miter = std::min(insetM / denom, insetM * 2.0);
   out.append(curr + bis * miter);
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

// Compute a tiny outward offset polygon (e.g. 2.5 cm) so horizontal floor divider lines never Z-fight facade faces
QPolygonF outwardOffsetRing(const QPolygonF &ccwRing, double offsetM) {
 const int n = ccwRing.size();
 if (n < 3) return ccwRing;
 QPolygonF out;
 out.reserve(n);
 for (int i = 0; i < n; ++i) {
  const QPointF prev = ccwRing[(i + n - 1) % n];
  const QPointF curr = ccwRing[i];
  const QPointF next = ccwRing[(i + 1) % n];
  const QPointF e1 = curr - prev;
  const QPointF e2 = next - curr;
  const double l1 = std::hypot(e1.x(), e1.y());
  const double l2 = std::hypot(e2.x(), e2.y());
  if (l1 < 1e-4 || l2 < 1e-4) {
   out.append(curr);
   continue;
  }
  // CCW outward unit normals: (ey/l, -ex/l)
  const QPointF n1(e1.y() / l1, -e1.x() / l1);
  const QPointF n2(e2.y() / l2, -e2.x() / l2);
  QPointF bis = n1 + n2;
  const double bLen = std::hypot(bis.x(), bis.y());
  if (bLen < 1e-4) {
   out.append(curr + n1 * offsetM);
  } else {
   bis /= bLen;
   const double denom = std::max(0.45, bis.x() * n1.x() + bis.y() * n1.y());
   const double miter = std::min(offsetM / denom, offsetM * 2.0);
   out.append(curr + bis * miter);
  }
 }
 return out;
}

QPolygonF subdivideRingForTerrain(const QPolygonF &ring, double maxSegM = 11.0) {
 QPolygonF clean = cleanPolygonRing(ring);
 if (clean.size() < 3) return clean;
 QPolygonF out;
 out.reserve(clean.size() * 2);
 const int n = clean.size();
 for (int i = 0; i < n; ++i) {
  const QPointF a = clean[i];
  const QPointF b = clean[(i + 1) % n];
  const double len = QLineF(a, b).length();
  const int steps = std::clamp(int(std::ceil(len / maxSegM)), 1, 24);
  for (int s = 0; s < steps; ++s) {
   out.append(a + (b - a) * (double(s) / steps));
  }
 }
 return out;
}

// High-speed vertex + face accumulator that commits clean n-gons & quads via SUGeometryInput -> SUEntitiesFill
struct SuMeshBuilder {
 QVector<SUPoint3D> vertices;
 struct FaceRec {
  QVector<size_t> outer;
  QVector<QVector<size_t>> holes;
  SUMaterialRef mat{};
  bool softEdges = false;
 };
 QVector<FaceRec> faces;

 size_t addVertex(double xM, double yM, double zM) {
  const size_t idx = size_t(vertices.size());
  vertices.append(toSuPoint(xM, yM, zM));
  return idx;
 }

 void addQuad(const QPointF &a, double az, const QPointF &b, double bz,
              const QPointF &c, double cz, const QPointF &d, double dz,
              SUMaterialRef mat, bool softEdges = false) {
  FaceRec f;
  f.outer = {addVertex(a.x(), a.y(), az), addVertex(b.x(), b.y(), bz),
             addVertex(c.x(), c.y(), cz), addVertex(d.x(), d.y(), dz)};
  f.mat = mat;
  f.softEdges = softEdges;
  faces.append(std::move(f));
 }

 // Clean 6-face tapered architectural prism (exact outward normals) for sculpted low-poly cars & scale figures
 void addTaperedBox(double bx0, double bx1, double by0, double by1, double z0,
                    double tx0, double tx1, double ty0, double ty1, double z1,
                    SUMaterialRef sideMat, SUMaterialRef topMat, bool includeBottom = true) {
  const QPointF b0(bx0, by0), b1(bx1, by0), b2(bx1, by1), b3(bx0, by1);
  const QPointF t0(tx0, ty0), t1(tx1, ty0), t2(tx1, ty1), t3(tx0, ty1);
  addQuad(b0, z0, b1, z0, t1, z1, t0, z1, sideMat, false); // -Y
  addQuad(b1, z0, b2, z0, t2, z1, t1, z1, sideMat, false); // +X
  addQuad(b2, z0, b3, z0, t3, z1, t2, z1, sideMat, false); // +Y
  addQuad(b3, z0, b0, z0, t0, z1, t3, z1, sideMat, false); // -X
  addQuad(t0, z1, t1, z1, t2, z1, t3, z1, topMat, false);  // +Z
  if (includeBottom) addQuad(b3, z0, b2, z0, b1, z0, b0, z0, sideMat, false); // -Z
 }

 void addTri(const QVector3D &a, const QVector3D &b, const QVector3D &c,
             SUMaterialRef mat, bool softEdges = false) {
  const QVector3D e1 = b - a;
  const QVector3D e2 = c - a;
  if (QVector3D::crossProduct(e1, e2).lengthSquared() < 1e-8f) return;
  FaceRec f;
  f.outer = {addVertex(a.x(), a.y(), a.z()), addVertex(b.x(), b.y(), b.z()), addVertex(c.x(), c.y(), c.z())};
  f.mat = mat;
  f.softEdges = softEdges;
  faces.append(std::move(f));
 }

 void addPolygon(const QVector<QPolygonF> &rings, double zM, bool upward, SUMaterialRef mat) {
  if (rings.isEmpty()) return;
  QPolygonF outer = cleanPolygonRing(rings[0]);
  if (outer.size() < 3) return;
  const double area = ringArea(outer);
  if (std::abs(area) < 0.05) return;
  if ((upward && area < 0.0) || (!upward && area > 0.0)) {
   std::reverse(outer.begin(), outer.end());
  }
  FaceRec rec;
  rec.mat = mat;
  rec.outer.reserve(outer.size());
  for (const auto &pt : outer) rec.outer.append(addVertex(pt.x(), pt.y(), zM));

  for (int ri = 1; ri < rings.size(); ++ri) {
   QPolygonF hole = cleanPolygonRing(rings[ri]);
   if (hole.size() < 3) continue;
   const double ha = ringArea(hole);
   if (std::abs(ha) < 0.05) continue;
   if ((upward && ha > 0.0) || (!upward && ha < 0.0)) {
    std::reverse(hole.begin(), hole.end());
   }
   QVector<size_t> hIdx;
   hIdx.reserve(hole.size());
   for (const auto &pt : hole) hIdx.append(addVertex(pt.x(), pt.y(), zM));
   rec.holes.append(std::move(hIdx));
  }
  faces.append(std::move(rec));
 }

 void addExtrudedBuilding(const QVector<QPolygonF> &rings, double baseZ, double topZ,
                          SUMaterialRef roofMat, SUMaterialRef wallMat) {
  if (rings.isEmpty() || topZ <= baseZ + 0.05) {
   addPolygon(rings, baseZ + 0.04, true, roofMat);
   return;
  }
  // Clean n-gon roof (+Z) and floor cap (-Z) — zero ugly triangulation diagonals!
  addPolygon(rings, topZ, true, roofMat);
  addPolygon(rings, baseZ, false, wallMat);

  // Clean 4-vertex quad walls along outer perimeter & courtyard holes
  for (int ri = 0; ri < rings.size(); ++ri) {
   QPolygonF ring = cleanPolygonRing(rings[ri]);
   if (ring.size() < 3) continue;
   const bool ccw = (ringArea(ring) > 0.0);
   // Outer wall normals face outward; hole wall normals face into the courtyard
   const bool needFlip = (ri == 0) ? !ccw : ccw;
   if (needFlip) std::reverse(ring.begin(), ring.end());
   const int n = ring.size();
   for (int i = 0; i < n; ++i) {
    const QPointF &a = ring[i];
    const QPointF &b = ring[(i + 1) % n];
    if (QLineF(a, b).length() < 0.03) continue;
    addQuad(a, baseZ, b, baseZ, b, topZ, a, topZ, wallMat, false);
   }
  }
 }

 void addExtrudedBuildingWithParapet(const QVector<QPolygonF> &rings, double baseZ, double topZ,
                                     SUMaterialRef roofMat, SUMaterialRef parapetCapMat, SUMaterialRef wallMat,
                                     bool allowParapet, bool *builtParapetOut = nullptr) {
  if (builtParapetOut) *builtParapetOut = false;
  if (allowParapet && rings.size() == 1 && (topZ - baseZ) >= 9.0) {
   QPolygonF outer = removeCollinearVertices(rings[0]);
   if (outer.size() >= 3) {
    if (ringArea(outer) < 0.0) std::reverse(outer.begin(), outer.end());
    const QPolygonF inner = safeParapetInset(outer, 0.35);
    if (!inner.isEmpty()) {
     const double parapetH = std::clamp((topZ - baseZ) * 0.055, 0.75, 0.95);
     const double roofDeckZ = topZ - parapetH;
     // 1. Floor cap (-Z)
     addPolygon({outer}, baseZ, false, wallMat);
     // 2. Outer facade walls (baseZ -> topZ, outward normals)
     const int n = outer.size();
     for (int i = 0; i < n; ++i) {
      const QPointF &a = outer[i];
      const QPointF &b = outer[(i + 1) % n];
      if (QLineF(a, b).length() < 0.03) continue;
      addQuad(a, baseZ, b, baseZ, b, topZ, a, topZ, wallMat, false);
     }
     // 3. Parapet coping top rim (outer with inner cutout at topZ, +Z)
     addPolygon({outer, inner}, topZ, true, parapetCapMat);
     // 4. Inner parapet walls (roofDeckZ -> topZ, normals facing INWARD toward roof deck)
     const int m = inner.size();
     for (int i = 0; i < m; ++i) {
      const QPointF &a = inner[i];
      const QPointF &b = inner[(i + 1) % m];
      if (QLineF(a, b).length() < 0.03) continue;
      addQuad(b, roofDeckZ, a, roofDeckZ, a, topZ, b, topZ, wallMat, false);
     }
     // 5. Recessed roof deck (inner at roofDeckZ, +Z)
     addPolygon({inner}, roofDeckZ, true, roofMat);
     if (builtParapetOut) *builtParapetOut = true;
     return;
    }
   }
  }
  addExtrudedBuilding(rings, baseZ, topZ, roofMat, wallMat);
 }

 // Drape a 2D polygon (outer + optional holes) smoothly onto 3D DEM terrain using Earcut + long-edge bisection
 void addDrapedPolygon(const QVector<QPolygonF> &rings,
                       const std::function<double(const QPointF &)> &zSampler,
                       SUMaterialRef mat, double maxEdgeM = 13.0) {
  if (rings.isEmpty()) return;
  using Pt = std::array<double, 2>;
  std::vector<std::vector<Pt>> poly;
  QVector<QPointF> allPts;
  for (int ri = 0; ri < rings.size(); ++ri) {
   QPolygonF sub = subdivideRingForTerrain(rings[ri], std::max(6.0, maxEdgeM * 0.85));
   if (sub.size() < 3) continue;
   if (ri == 0 && ringArea(sub) < 0.0) std::reverse(sub.begin(), sub.end());
   if (ri > 0 && ringArea(sub) > 0.0) std::reverse(sub.begin(), sub.end());
   std::vector<Pt> earRing;
   earRing.reserve(size_t(sub.size()));
   for (const auto &p : sub) {
    earRing.push_back({p.x(), p.y()});
    allPts.append(p);
   }
   poly.push_back(std::move(earRing));
  }
  if (poly.empty() || allPts.size() < 3) return;
  const auto indices = mapbox::earcut<uint32_t>(poly);

  std::function<void(const QPointF &, const QPointF &, const QPointF &, int)> emitDrapedTri =
   [&](const QPointF &a, const QPointF &b, const QPointF &c, int depth) {
    const double lab = QLineF(a, b).length();
    const double lbc = QLineF(b, c).length();
    const double lca = QLineF(c, a).length();
    if (depth < 3 && std::max({lab, lbc, lca}) > maxEdgeM) {
     if (lab >= lbc && lab >= lca) {
      const QPointF mid = (a + b) * 0.5;
      emitDrapedTri(a, mid, c, depth + 1);
      emitDrapedTri(mid, b, c, depth + 1);
      return;
     }
     if (lbc >= lca) {
      const QPointF mid = (b + c) * 0.5;
      emitDrapedTri(a, b, mid, depth + 1);
      emitDrapedTri(a, mid, c, depth + 1);
      return;
     }
     const QPointF mid = (c + a) * 0.5;
     emitDrapedTri(a, b, mid, depth + 1);
     emitDrapedTri(mid, b, c, depth + 1);
     return;
    }
    const double signed2 = (b.x() - a.x()) * (c.y() - a.y()) - (b.y() - a.y()) * (c.x() - a.x());
    const QPointF p1 = signed2 >= 0.0 ? b : c;
    const QPointF p2 = signed2 >= 0.0 ? c : b;
    addTri({float(a.x()), float(a.y()), float(zSampler(a))},
           {float(p1.x()), float(p1.y()), float(zSampler(p1))},
           {float(p2.x()), float(p2.y()), float(zSampler(p2))}, mat, true);
   };

  for (size_t i = 0; i + 2 < indices.size(); i += 3) {
   emitDrapedTri(allPts[int(indices[i])], allPts[int(indices[i + 1])], allPts[int(indices[i + 2])], 0);
  }
 }

 bool commit(const SketchUpWriteRuntime &api, SUEntitiesRef entities, bool weld = true) const {
  if (vertices.isEmpty() || faces.isEmpty() || !entities.ptr) return true;
  SUGeometryInputRef gi{};
  if (api.SUGeometryInputCreate(&gi) != 0 || !gi.ptr) return false;
  if (api.SUGeometryInputSetVertices(gi, size_t(vertices.size()), vertices.constData()) != 0) {
   api.SUGeometryInputRelease(&gi);
   return false;
  }
  for (const auto &fr : faces) {
   if (fr.outer.size() < 3) continue;
   SULoopInputRef outerLoop{};
   if (api.SULoopInputCreate(&outerLoop) != 0 || !outerLoop.ptr) continue;
   for (int k = 0; k < fr.outer.size(); ++k) {
    api.SULoopInputAddVertexIndex(outerLoop, fr.outer[k]);
    if (fr.softEdges && api.SULoopInputEdgeSetSoft && api.SULoopInputEdgeSetSmooth) {
     api.SULoopInputEdgeSetSoft(outerLoop, size_t(k), true);
     api.SULoopInputEdgeSetSmooth(outerLoop, size_t(k), true);
    }
   }
   size_t faceIdx = 0;
   if (api.SUGeometryInputAddFace(gi, &outerLoop, &faceIdx) != 0) {
    api.SULoopInputRelease(&outerLoop);
    continue;
   }
   if (api.SUGeometryInputFaceAddInnerLoop) {
    for (const auto &hole : fr.holes) {
     if (hole.size() < 3) continue;
     SULoopInputRef holeLoop{};
     if (api.SULoopInputCreate(&holeLoop) != 0 || !holeLoop.ptr) continue;
     for (size_t vi : hole) api.SULoopInputAddVertexIndex(holeLoop, vi);
     if (api.SUGeometryInputFaceAddInnerLoop(gi, faceIdx, &holeLoop) != 0) {
      api.SULoopInputRelease(&holeLoop);
     }
    }
   }
   if (fr.mat.ptr && api.SUGeometryInputFaceSetFrontMaterial) {
    SUMaterialInput mi{};
    mi.material = fr.mat;
    mi.num_uv_coords = 0;
    api.SUGeometryInputFaceSetFrontMaterial(gi, faceIdx, &mi);
    if (api.SUGeometryInputFaceSetBackMaterial) {
     api.SUGeometryInputFaceSetBackMaterial(gi, faceIdx, &mi);
    }
   }
  }
  const int fillRes = api.SUEntitiesFill(entities, gi, weld);
  api.SUGeometryInputRelease(&gi);
  return fillRes == 0;
 }
};

// Lightweight edge-only builder for toggleable horizontal building floor lines (Tag: GA_ChiPhanTang)
struct SuEdgeBuilder {
 QVector<SUPoint3D> vertices;
 QVector<QPair<size_t, size_t>> edges;

 void addSegment(const QPointF &a, const QPointF &b, double z) {
  if (QLineF(a, b).length() < 0.08) return;
  const size_t i0 = size_t(vertices.size());
  vertices.append(toSuPoint(a.x(), a.y(), z));
  vertices.append(toSuPoint(b.x(), b.y(), z));
  edges.append({i0, i0 + 1});
 }

 int addBuildingFloorLines(const QPolygonF &outerRing, double baseZ, double topZ, double floorH, bool hasParapet) {
  const double h = topZ - baseZ;
  if (h < 5.5 || floorH < 2.2) return 0;
  QPolygonF ccw = removeCollinearVertices(outerRing);
  if (ccw.size() < 3) return 0;
  if (ringArea(ccw) < 0.0) std::reverse(ccw.begin(), ccw.end());
  const QPolygonF ring = outwardOffsetRing(ccw, 0.025);
  const int n = ring.size();
  if (n < 3) return 0;

  const double maxLineZ = hasParapet ? (topZ - 1.35) : (topZ - 1.0);
  int added = 0;
  for (double z = baseZ + floorH; z < maxLineZ; z += floorH) {
   const size_t vBase = size_t(vertices.size());
   for (int i = 0; i < n; ++i) {
    vertices.append(toSuPoint(ring[i].x(), ring[i].y(), z));
   }
   for (int i = 0; i < n; ++i) {
    const int j = (i + 1) % n;
    if (QLineF(ring[i], ring[j]).length() < 0.25) continue;
    edges.append({vBase + size_t(i), vBase + size_t(j)});
    ++added;
   }
  }
  return added;
 }

 bool commit(const SketchUpWriteRuntime &api, SUEntitiesRef entities) const {
  if (edges.isEmpty() || vertices.isEmpty() || !entities.ptr) return true;
  if (api.SUGeometryInputCreate && api.SUGeometryInputSetVertices &&
      api.SUGeometryInputAddEdge && api.SUEntitiesFill && api.SUGeometryInputRelease) {
   SUGeometryInputRef gi{};
   if (api.SUGeometryInputCreate(&gi) == 0 && gi.ptr) {
    if (api.SUGeometryInputSetVertices(gi, size_t(vertices.size()), vertices.constData()) == 0) {
     for (const auto &e : edges) {
      size_t eIdx = 0;
      api.SUGeometryInputAddEdge(gi, e.first, e.second, &eIdx);
     }
     const int res = api.SUEntitiesFill(entities, gi, false);
     api.SUGeometryInputRelease(&gi);
     if (res == 0) return true;
    } else {
     api.SUGeometryInputRelease(&gi);
    }
   }
  }
  // Fallback: direct SUEdgeCreate + SUEntitiesAddEdges
  if (api.SUEdgeCreate && api.SUEntitiesAddEdges) {
   QVector<SUEdgeRef> raw;
   raw.reserve(edges.size());
   for (const auto &e : edges) {
    SUEdgeRef er{};
    if (api.SUEdgeCreate(&er, &vertices[int(e.first)], &vertices[int(e.second)]) == 0 && er.ptr) {
     raw.append(er);
    }
   }
   if (!raw.isEmpty()) {
    return api.SUEntitiesAddEdges(entities, size_t(raw.size()), raw.constData()) == 0;
   }
  }
  return false;
 }
};

// Creates a lightweight built-in Architectural Tree Component (used when user hasn't picked a custom .skp tree library).
// Users can still right-click "Reload..." on GA_Tree_Arch in SketchUp to swap all trees at once!
SUComponentDefinitionRef createDefaultTreeComponent(const SketchUpWriteRuntime &api,
                                                    SUModelRef model,
                                                    SUMaterialRef barkMat,
                                                    SUMaterialRef leafMat) {
 SUComponentDefinitionRef def{};
 if (!api.SUComponentDefinitionCreate || !api.SUModelAddComponentDefinitions ||
     !api.SUComponentDefinitionGetEntities) {
  return def;
 }
 if (api.SUComponentDefinitionCreate(&def) != 0 || !def.ptr) return {};
 if (api.SUComponentDefinitionSetName) {
  api.SUComponentDefinitionSetName(def, "GA_Tree_Arch");
 }
 if (api.SUModelAddComponentDefinitions(model, 1, &def) != 0) return {};

 SUEntitiesRef ent{};
 if (api.SUComponentDefinitionGetEntities(def, &ent) != 0 || !ent.ptr) return def;

 SuMeshBuilder mb;
 static constexpr double kCos6[6] = {1.0, 0.5, -0.5, -1.0, -0.5, 0.5};
 static constexpr double kSin6[6] = {0.0, 0.866025404, 0.866025404, 0.0, -0.866025404, -0.866025404};
 const double rBot = 0.22, rTop = 0.14, trunkH = 2.6;
 const double cr = 2.6, z0 = 2.3, z1 = 4.2, z2 = 6.2, z3 = 7.4;

 // 6-sided clean tapered wood trunk
 for (int i = 0; i < 6; ++i) {
  const int j = (i + 1) % 6;
  mb.addQuad({kCos6[i] * rBot, kSin6[i] * rBot}, 0.0,
             {kCos6[j] * rBot, kSin6[j] * rBot}, 0.0,
             {kCos6[j] * rTop, kSin6[j] * rTop}, trunkH,
             {kCos6[i] * rTop, kSin6[i] * rTop}, trunkH, barkMat, true);
 }

 // Sculpted 3-tier architectural maquette crown
 const QVector3D pBot(0, 0, float(z0));
 const QVector3D pTop(0, 0, float(z3));
 auto rpt = [](int idx, double r, double off) {
  const double a = idx * M_PI / 3.0 + off;
  return QPointF(std::cos(a) * r, std::sin(a) * r);
 };
 for (int i = 0; i < 6; ++i) {
  const int j = (i + 1) % 6;
  const QPointF l0 = rpt(i, cr, 0.0), l1 = rpt(j, cr, 0.0);
  const QPointF u0 = rpt(i, cr * 0.72, 0.25), u1 = rpt(j, cr * 0.72, 0.25);
  mb.addTri(pBot, {float(l1.x()), float(l1.y()), float(z1)}, {float(l0.x()), float(l0.y()), float(z1)}, leafMat, true);
  mb.addQuad(l0, z1, l1, z1, u1, z2, u0, z2, leafMat, true);
  mb.addTri({float(u0.x()), float(u0.y()), float(z2)}, {float(u1.x()), float(u1.y()), float(z2)}, pTop, leafMat, true);
 }

 mb.commit(api, ent, true);
 return def;
}

// Built-in Architectural Low-Poly Car Component (facing +X, Z=0 ground flush, body inherits per-instance paint material!)
SUComponentDefinitionRef createLowPolyCarComponent(const SketchUpWriteRuntime &api,
                                                   SUModelRef model,
                                                   const char *compName,
                                                   bool isSuv,
                                                   SUMaterialRef glassMat,
                                                   SUMaterialRef tireMat) {
 SUComponentDefinitionRef def{};
 if (!api.SUComponentDefinitionCreate || !api.SUModelAddComponentDefinitions ||
     !api.SUComponentDefinitionGetEntities) {
  return def;
 }
 if (api.SUComponentDefinitionCreate(&def) != 0 || !def.ptr) return {};
 if (api.SUComponentDefinitionSetName) api.SUComponentDefinitionSetName(def, compName);
 if (api.SUModelAddComponentDefinitions(model, 1, &def) != 0) return {};

 SUEntitiesRef ent{};
 if (api.SUComponentDefinitionGetEntities(def, &ent) != 0 || !ent.ptr) return def;

 SuMeshBuilder mb;
 const SUMaterialRef bodyMat{}; // Default material -> inherits clean neutral car paint per placed instance!
 if (!isSuv) {
  // Sleek Architectural Sedan (4.40 m x 1.78 m x 1.40 m)
  mb.addTaperedBox(-2.18, 2.20, -0.89, 0.89, 0.24, -2.12, 2.10, -0.86, 0.86, 0.78, bodyMat, bodyMat, true);
  // Subtle sloped front hood fairing
  mb.addTaperedBox(0.70, 2.10, -0.85, 0.85, 0.78, 0.75, 1.98, -0.80, 0.80, 0.84, bodyMat, bodyMat, false);
  // Sculpted dark-glass cabin greenhouse + body-colored roof cap
  mb.addTaperedBox(-1.42, 0.78, -0.82, 0.82, 0.78, -0.95, 0.22, -0.64, 0.64, 1.38, glassMat, bodyMat, false);
  // 4 clean low-poly wheels
  for (double wx : {-1.34, 1.32}) {
   for (double wy : {-0.80, 0.80}) {
    mb.addTaperedBox(wx - 0.30, wx + 0.30, wy - 0.11, wy + 0.11, 0.0,
                     wx - 0.24, wx + 0.24, wy - 0.11, wy + 0.11, 0.56, tireMat, tireMat, true);
   }
  }
 } else {
  // Sleek Architectural Crossover / SUV (4.55 m x 1.88 m x 1.66 m)
  mb.addTaperedBox(-2.24, 2.28, -0.94, 0.94, 0.30, -2.18, 2.18, -0.90, 0.90, 0.92, bodyMat, bodyMat, true);
  mb.addTaperedBox(-2.05, 0.86, -0.86, 0.86, 0.92, -1.78, 0.36, -0.72, 0.72, 1.66, glassMat, bodyMat, false);
  for (double wx : {-1.38, 1.38}) {
   for (double wy : {-0.84, 0.84}) {
    mb.addTaperedBox(wx - 0.34, wx + 0.34, wy - 0.12, wy + 0.12, 0.0,
                     wx - 0.28, wx + 0.28, wy - 0.12, wy + 0.12, 0.64, tireMat, tireMat, true);
   }
  }
 }
 mb.commit(api, ent, true);
 return def;
}

// Built-in Architectural Low-Poly Scale Figure Component (1.66..1.72 m tall, Z=0 flush, inherits muted architectural tone!)
SUComponentDefinitionRef createLowPolyPersonComponent(const SketchUpWriteRuntime &api,
                                                      SUModelRef model,
                                                      const char *compName,
                                                      double heightM,
                                                      bool walking) {
 SUComponentDefinitionRef def{};
 if (!api.SUComponentDefinitionCreate || !api.SUModelAddComponentDefinitions ||
     !api.SUComponentDefinitionGetEntities) {
  return def;
 }
 if (api.SUComponentDefinitionCreate(&def) != 0 || !def.ptr) return {};
 if (api.SUComponentDefinitionSetName) api.SUComponentDefinitionSetName(def, compName);
 if (api.SUModelAddComponentDefinitions(model, 1, &def) != 0) return {};

 SUEntitiesRef ent{};
 if (api.SUComponentDefinitionGetEntities(def, &ent) != 0 || !ent.ptr) return def;

 SuMeshBuilder mb;
 const SUMaterialRef figMat{}; // Default material -> inherits muted charcoal/warm-gray/sand tone per placed instance
 const double s = heightM / 1.72;
 const double stride = walking ? 0.13 * s : 0.02 * s;
 // Left & Right tapered legs
 mb.addTaperedBox(-0.07 * s + stride, 0.06 * s + stride, -0.14 * s, -0.02 * s, 0.0,
                  -0.07 * s, 0.07 * s, -0.13 * s, -0.01 * s, 0.82 * s, figMat, figMat, true);
 mb.addTaperedBox(-0.06 * s - stride, 0.07 * s - stride, 0.02 * s, 0.14 * s, 0.0,
                  -0.07 * s, 0.07 * s, 0.01 * s, 0.13 * s, 0.82 * s, figMat, figMat, true);
 // Sculpted architectural torso / coat
 mb.addTaperedBox(-0.09 * s, 0.09 * s, -0.15 * s, 0.15 * s, 0.78 * s,
                  -0.11 * s, 0.11 * s, -0.22 * s, 0.22 * s, 1.42 * s, figMat, figMat, true);
 // Faceted architectural head
 mb.addTaperedBox(-0.08 * s, 0.08 * s, -0.08 * s, 0.08 * s, 1.46 * s,
                  -0.07 * s, 0.07 * s, -0.07 * s, 0.07 * s, 1.72 * s, figMat, figMat, true);

 mb.commit(api, ent, true);
 return def;
}

// Marching Squares 3D DEM Contour Line Extractor (Tag: GA_DuongDongMuc)
int extractDemContours(SuEdgeBuilder &eb,
                       const QPolygonF &boundary,
                       const std::function<double(const QPointF &)> &zSampler) {
 const QRectF b = boundary.boundingRect();
 if (b.width() < 10.0 || b.height() < 10.0) return 0;
 constexpr int N = 48;
 const double dx = b.width() / N, dy = b.height() / N;
 QVector<double> grid((N + 1) * (N + 1), 0.0);
 double minZ = 1e9, maxZ = -1e9;
 for (int gy = 0; gy <= N; ++gy) {
  for (int gx = 0; gx <= N; ++gx) {
   const QPointF pt(b.left() + gx * dx, b.top() + gy * dy);
   const double z = zSampler(pt);
   grid[gy * (N + 1) + gx] = z;
   if (boundary.containsPoint(pt, Qt::OddEvenFill)) {
    minZ = std::min(minZ, z);
    maxZ = std::max(maxZ, z);
   }
  }
 }
 const double span = maxZ - minZ;
 if (!std::isfinite(span) || span < 1.5) return 0;
 const double step = (span > 45.0) ? 5.0 : ((span > 18.0) ? 2.0 : 1.0);
 const double startLvl = std::ceil(minZ / step) * step;
 int segCount = 0;

 for (double lvl = startLvl; lvl <= maxZ; lvl += step) {
  for (int gy = 0; gy < N; ++gy) {
   for (int gx = 0; gx < N; ++gx) {
    const QPointF p00(b.left() + gx * dx, b.top() + gy * dy);
    const QPointF p10(b.left() + (gx + 1) * dx, b.top() + gy * dy);
    const QPointF p11(b.left() + (gx + 1) * dx, b.top() + (gy + 1) * dy);
    const QPointF p01(b.left() + gx * dx, b.top() + (gy + 1) * dy);
    if (!boundary.containsPoint((p00 + p11) * 0.5, Qt::OddEvenFill)) continue;

    const double z00 = grid[gy * (N + 1) + gx];
    const double z10 = grid[gy * (N + 1) + gx + 1];
    const double z11 = grid[(gy + 1) * (N + 1) + gx + 1];
    const double z01 = grid[(gy + 1) * (N + 1) + gx];
    QPointF pts[4];
    int nPts = 0;
    auto checkEdge = [&](const QPointF &a, double za, const QPointF &c, double zc) {
     if ((za <= lvl && zc > lvl) || (zc <= lvl && za > lvl)) {
      const double t = (lvl - za) / (zc - za);
      if (nPts < 4) pts[nPts++] = a + (c - a) * std::clamp(t, 0.0, 1.0);
     }
    };
    checkEdge(p00, z00, p10, z10);
    checkEdge(p10, z10, p11, z11);
    checkEdge(p11, z11, p01, z01);
    checkEdge(p01, z01, p00, z00);
    if (nPts == 2) {
     eb.addSegment(pts[0], pts[1], lvl + 0.08);
     ++segCount;
    } else if (nPts == 4) {
     eb.addSegment(pts[0], pts[1], lvl + 0.08);
     eb.addSegment(pts[2], pts[3], lvl + 0.08);
     segCount += 2;
    }
   }
  }
 }
 return segCount;
}

} // namespace

bool sketchUpDirectExportAvailable() {
 return SketchUpWriteRuntime::instance().ready;
}

bool exportSketchUpSkp(const Project &project,
                       const QVector<Layer> &layers,
                       const Palette &palette,
                       const QString &diagram,
                       const QString &filePath,
                       const SkpExportOptions &options,
                       const PlotDesign *plot,
                       const MassingConfig *massing,
                       const TerrainGrid *dem,
                       const QVector<ImportedModel3D> *models3d,
                       SkpExportSummary *summaryOut) {
 SkpExportSummary summary;
 auto &api = SketchUpWriteRuntime::instance();
 if (!api.ready) {
  summary.error = QString::fromUtf8("Không tìm thấy SketchUpAPI.dll trên máy để ghi trực tiếp .skp.");
  if (summaryOut) *summaryOut = summary;
  return false;
 }

 SUModelRef model{};
 if (api.SUModelCreate(&model) != 0 || !model.ptr) {
  summary.error = QString::fromUtf8("Không khởi tạo được tài liệu SketchUp (.skp).");
  if (summaryOut) *summaryOut = summary;
  return false;
 }

 // 1. Set exact Metric Units (Metres, Decimal, 0.00 m precision)
 if (api.SUModelGetOptionsManager && api.SUOptionsManagerGetOptionsProviderByName &&
     api.SUOptionsProviderSetValue && api.SUTypedValueCreate &&
     api.SUTypedValueSetInt32 && api.SUTypedValueRelease) {
  SUOptionsManagerRef optMgr{};
  if (api.SUModelGetOptionsManager(model, &optMgr) == 0 && optMgr.ptr) {
   SUOptionsProviderRef units{};
   if (api.SUOptionsManagerGetOptionsProviderByName(optMgr, "UnitsOptions", &units) == 0 && units.ptr) {
    auto setIntOpt = [&](const char *key, int32_t val) {
     SUTypedValueRef tv{};
     if (api.SUTypedValueCreate(&tv) == 0 && tv.ptr) {
      api.SUTypedValueSetInt32(tv, val);
      api.SUOptionsProviderSetValue(units, key, tv);
      api.SUTypedValueRelease(&tv);
     }
    };
    setIntOpt("LengthFormat", 0);    // Decimal
    setIntOpt("LengthUnit", 4);      // Metres
    setIntOpt("LengthPrecision", 2); // 0.00 m
   }
  }
 }

 // 1B. Bake true site Geo-Location & Architectural Solar Shadows (SULocation + SUShadowInfo)
 if (options.geoLocationShadows && std::isfinite(project.site.lat) && std::isfinite(project.site.lon)) {
  if (api.SUModelGetLocation && api.SULocationSetLatLong) {
   SULocationRef loc{};
   if (api.SUModelGetLocation(model, &loc) == 0 && loc.ptr) {
    api.SULocationSetLatLong(loc, project.site.lat, project.site.lon);
    if (api.SULocationSetNorthAngle) api.SULocationSetNorthAngle(loc, 0.0);
   }
  }
  if (api.SUModelGetShadowInfo && api.SUShadowInfoSetValue &&
      api.SUTypedValueCreate && api.SUTypedValueRelease) {
   SUShadowInfoRef si{};
   if (api.SUModelGetShadowInfo(model, &si) == 0 && si.ptr) {
    auto setShadowDouble = [&](const char *key, double val) -> bool {
     if (!api.SUTypedValueSetDouble) return false;
     SUTypedValueRef tv{};
     if (api.SUTypedValueCreate(&tv) != 0 || !tv.ptr) return false;
     api.SUTypedValueSetDouble(tv, val);
     const int r = api.SUShadowInfoSetValue(si, key, tv);
     api.SUTypedValueRelease(&tv);
     return r == 0;
    };
    auto setShadowBool = [&](const char *key, bool val) -> bool {
     if (!api.SUTypedValueSetBool) return false;
     SUTypedValueRef tv{};
     if (api.SUTypedValueCreate(&tv) != 0 || !tv.ptr) return false;
     api.SUTypedValueSetBool(tv, val);
     const int r = api.SUShadowInfoSetValue(si, key, tv);
     api.SUTypedValueRelease(&tv);
     return r == 0;
    };
    auto setShadowInt = [&](const char *key, int32_t val) -> bool {
     if (!api.SUTypedValueSetInt32) return false;
     SUTypedValueRef tv{};
     if (api.SUTypedValueCreate(&tv) != 0 || !tv.ptr) return false;
     api.SUTypedValueSetInt32(tv, val);
     const int r = api.SUShadowInfoSetValue(si, key, tv);
     api.SUTypedValueRelease(&tv);
     return r == 0;
    };
    auto setShadowString = [&](const char *key, const QString &val) -> bool {
     if (!api.SUTypedValueSetString) return false;
     SUTypedValueRef tv{};
     if (api.SUTypedValueCreate(&tv) != 0 || !tv.ptr) return false;
     const QByteArray u8 = val.toUtf8();
     api.SUTypedValueSetString(tv, u8.constData());
     const int r = api.SUShadowInfoSetValue(si, key, tv);
     api.SUTypedValueRelease(&tv);
     return r == 0;
    };
    auto setShadowTime = [&](const char *key, int64_t utcEpochSec) -> bool {
     if (!api.SUTypedValueSetTime) return false;
     SUTypedValueRef tv{};
     if (api.SUTypedValueCreate(&tv) != 0 || !tv.ptr) return false;
     api.SUTypedValueSetTime(tv, utcEpochSec);
     const int r = api.SUShadowInfoSetValue(si, key, tv);
     api.SUTypedValueRelease(&tv);
     return r == 0;
    };

    const bool inVietnam = (project.site.lat >= 8.0 && project.site.lat <= 24.0 &&
                            project.site.lon >= 102.0 && project.site.lon <= 110.5);
    const double tzOffset = inVietnam ? 7.0 : std::round(project.site.lon / 15.0);
    const QDate baseDate = QDate(2025, 1, 1).addDays(std::clamp(options.solarDayOfYear, 1, 365) - 1);
    const double clampedHour = std::clamp(options.solarHour, 6.0, 18.5);
    const QDateTime utcMidnight(baseDate, QTime(0, 0, 0), QTimeZone::utc());
    const int64_t shadowUtcEpoch = int64_t(utcMidnight.toSecsSinceEpoch()) +
                                   int64_t(std::llround((clampedHour - tzOffset) * 3600.0));

    bool okLat = setShadowDouble("Latitude", project.site.lat);
    bool okLon = setShadowDouble("Longitude", project.site.lon);
    setShadowDouble("TZOffset", tzOffset);
    setShadowDouble("NorthAngle", 0.0);
    setShadowString("City", project.site.name.isEmpty() ? QStringLiteral("GroundAtlas Site") : project.site.name);
    setShadowString("Country", inVietnam ? QStringLiteral("Vietnam") : QStringLiteral("GroundAtlas"));
    setShadowTime("ShadowTime", shadowUtcEpoch);
    setShadowBool("DisplayShadows", true);
    setShadowBool("UseSunForAllShading", true);
    setShadowInt("Dark", 45);
    setShadowInt("Light", 80);
    summary.shadowInfoConfigured = (okLat && okLon);
   }
  }
 }

 // 1C. Clean White Gallery Architectural Style via SURenderingOptions (no default SketchUp green/gray ground!)
 if (options.includePresetScenes && api.SUModelGetRenderingOptions && api.SURenderingOptionsSetValue &&
     api.SUTypedValueCreate && api.SUTypedValueRelease) {
  SURenderingOptionsRef ro{};
  if (api.SUModelGetRenderingOptions(model, &ro) == 0 && ro.ptr) {
   auto setRoColor = [&](const char *key, uint8_t r, uint8_t g, uint8_t b) {
    if (!api.SUTypedValueSetColor) return;
    SUTypedValueRef tv{};
    if (api.SUTypedValueCreate(&tv) == 0 && tv.ptr) {
     const SUColor c{r, g, b, 255};
     api.SUTypedValueSetColor(tv, &c);
     api.SURenderingOptionsSetValue(ro, key, tv);
     api.SUTypedValueRelease(&tv);
    }
   };
   auto setRoBool = [&](const char *key, bool v) {
    if (!api.SUTypedValueSetBool) return;
    SUTypedValueRef tv{};
    if (api.SUTypedValueCreate(&tv) == 0 && tv.ptr) {
     api.SUTypedValueSetBool(tv, v);
     api.SURenderingOptionsSetValue(ro, key, tv);
     api.SUTypedValueRelease(&tv);
    }
   };
   auto setRoInt = [&](const char *key, int32_t v) {
    if (!api.SUTypedValueSetInt32) return;
    SUTypedValueRef tv{};
    if (api.SUTypedValueCreate(&tv) == 0 && tv.ptr) {
     api.SUTypedValueSetInt32(tv, v);
     api.SURenderingOptionsSetValue(ro, key, tv);
     api.SUTypedValueRelease(&tv);
    }
   };
   setRoColor("BackgroundColor", 250, 250, 249);
   setRoColor("SkyColor", 236, 243, 250);
   setRoColor("GroundColor", 244, 243, 239);
   setRoBool("DrawGround", false);
   setRoBool("DrawHorizon", false);
   setRoBool("DisplayFog", false);
   setRoBool("DrawSilhouettes", true);
   setRoInt("SilhouetteWidth", 2);
   setRoInt("EdgeDisplayMode", 1);
  }
 }

 SUEntitiesRef rootEnt{};
 if (api.SUModelGetEntities(model, &rootEnt) != 0 || !rootEnt.ptr) {
  api.SUModelRelease(&model);
  summary.error = QString::fromUtf8("Lỗi khởi tạo root entities của SketchUp.");
  if (summaryOut) *summaryOut = summary;
  return false;
 }

 // 2. Create clean architectural Tags (Layers)
 QHash<QString, SULayerRef> suLayers;
 auto createTag = [&](const QString &name) -> SULayerRef {
  if (suLayers.contains(name)) return suLayers.value(name);
  SULayerRef lay{};
  if (api.SULayerCreate && api.SULayerSetName && api.SUModelAddLayers &&
      api.SULayerCreate(&lay) == 0 && lay.ptr) {
   const QByteArray u8 = name.toUtf8();
   api.SULayerSetName(lay, u8.constData());
   if (api.SUModelAddLayers(model, 1, &lay) == 0) {
    suLayers.insert(name, lay);
    summary.tagsCreated.append(name);
    return lay;
   }
  }
  return {};
 };

 const SULayerRef tagTerrain   = createTag(QStringLiteral("GA_DiaHinh"));
 const SULayerRef tagSidewalk  = createTag(QStringLiteral("GA_ViaHe"));
 const SULayerRef tagWater     = createTag(QStringLiteral("GA_MatNuoc"));
 const SULayerRef tagGreen     = createTag(QStringLiteral("GA_CayXanh_Nen"));
 const SULayerRef tagRoads     = createTag(QStringLiteral("GA_GiaoThong"));
 const SULayerRef tagBuildings = createTag(QStringLiteral("GA_CongTrinh"));
 const SULayerRef tagFloorLines = options.architecturalDetails ? createTag(QStringLiteral("GA_ChiPhanTang")) : SULayerRef{};
 const SULayerRef tagTrees     = createTag(QStringLiteral("GA_CayXanh"));
 const SULayerRef tagCars      = options.includeEntourage ? createTag(QStringLiteral("GA_XeCo")) : SULayerRef{};
 const SULayerRef tagPeople    = options.includeEntourage ? createTag(QStringLiteral("GA_Nguoi_TienIch")) : SULayerRef{};
 const SULayerRef tagPlot      = createTag(QStringLiteral("GA_RanhKhuDat"));
 const SULayerRef tagMassing   = createTag(QStringLiteral("GA_PhuongAn"));
 const SULayerRef tagModels3d  = createTag(QStringLiteral("GA_MoHinh3D"));

 // 3. Render-Ready Material cache (keyed by semantic prefix + RGBA so Enscape/D5/Lumion auto-recognize Water/Grass/Asphalt/Concrete!)
 QHash<QString, SUMaterialRef> matCache;
 auto getMat = [&](const QColor &c, const QString &prefix = QStringLiteral("GA_Mat")) -> SUMaterialRef {
  const QColor safe = c.isValid() ? c : QColor("#dcd7ce");
  const QString key = QStringLiteral("%1_%2_%3_%4_%5").arg(prefix).arg(safe.red()).arg(safe.green()).arg(safe.blue()).arg(safe.alpha());
  if (matCache.contains(key)) return matCache.value(key);
  SUMaterialRef m{};
  if (!api.SUMaterialCreate || !api.SUMaterialSetColor || !api.SUModelAddMaterials) return m;
  if (api.SUMaterialCreate(&m) != 0 || !m.ptr) return {};
  if (api.SUMaterialSetName) {
   const QByteArray mn = QStringLiteral("%1_%2_%3_%4").arg(prefix).arg(safe.red()).arg(safe.green()).arg(safe.blue()).toUtf8();
   api.SUMaterialSetName(m, mn.constData());
  }
  const SUColor sc{uint8_t(safe.red()), uint8_t(safe.green()), uint8_t(safe.blue()), uint8_t(safe.alpha())};
  api.SUMaterialSetColor(m, &sc);
  if (api.SUMaterialSetOpacity && safe.alpha() < 252) {
   api.SUMaterialSetOpacity(m, std::clamp(double(safe.alphaF()), 0.15, 1.0));
  }
  if (api.SUModelAddMaterials(model, 1, &m) == 0) {
   matCache.insert(key, m);
   return m;
  }
  return {};
 };

 // Helper: create a named SUGroup attached to parentEntities & assigned to a Tag
 auto makeGroup = [&](SUEntitiesRef parentEnt, const QString &name, SULayerRef tag, SUEntitiesRef *outEnt) -> SUGroupRef {
  SUGroupRef g{};
  if (api.SUGroupCreate(&g) != 0 || !g.ptr) return {};
  if (api.SUGroupSetName) {
   const QByteArray gn = name.toUtf8();
   api.SUGroupSetName(g, gn.constData());
  }
  if (api.SUEntitiesAddGroup(parentEnt, g) != 0) return {};
  if (tag.ptr && api.SUGroupToDrawingElement && api.SUDrawingElementSetLayer) {
   api.SUDrawingElementSetLayer(api.SUGroupToDrawingElement(g), tag);
  }
  if (outEnt) api.SUGroupGetEntities(g, outEnt);
  return g;
 };

 // 4. Terrain DEM sampler (exact match with scene.cpp / viewport.cpp)
 const bool useDem = (options.includeTerrain && dem && dem->valid);
 double demBase = 0.0;
 if (useDem) {
  demBase = 1e9;
  for (const auto &v : dem->values) {
   if (std::isfinite(v)) demBase = std::min(demBase, double(v));
  }
  if (!std::isfinite(demBase) || demBase > 1e8) demBase = 0.0;
 }
 auto terrainZ = [&](const QPointF &pt) -> double {
  if (!useDem) return 0.0;
  const QPointF ll = geographicPoint(pt, project.site);
  const double v = dem->sample(ll.x(), ll.y(), demBase);
  return std::isfinite(v) ? std::max(0.0, (v - demBase) * 1.35) : 0.0;
 };

 // 5. Boundary path + flat architectural curb datum (+0.15 m sidewalks/blocks vs 0.00 m clean merged road asphalt!)
 const QPolygonF boundary = project.site.boundary.isEmpty() ? primitiveBoundary(project.site) : project.site.boundary;
 QPainterPath boundaryPath;
 boundaryPath.setFillRule(Qt::WindingFill);
 if (boundary.size() >= 3) boundaryPath.addPolygon(boundary);
 boundaryPath.closeSubpath();

 const double curbHeightM = useDem ? 0.0 : 0.15;
 const SUMaterialRef groundMat = getMat(palette.paper, QStringLiteral("Concrete_Sidewalk"));
 const SUMaterialRef curbMat   = getMat(palette.paper.darker(112), QStringLiteral("Concrete_Curb"));
 const SUMaterialRef plinthMat = getMat(palette.paper.darker(122), QStringLiteral("Stone_Plinth"));

 if (useDem) {
  SUEntitiesRef ent{};
  makeGroup(rootEnt, QStringLiteral("GA_DiaHinh"), tagTerrain, &ent);
  SuMeshBuilder mb;
  const QRectF b = boundary.boundingRect();
  const int N = 40;
  const double dx = b.width() / N, dy = b.height() / N;
  for (int gy = 0; gy < N; ++gy) {
   for (int gx = 0; gx < N; ++gx) {
    const QPointF p00(b.left() + gx * dx, b.top() + gy * dy);
    const QPointF p10(b.left() + (gx + 1) * dx, b.top() + gy * dy);
    const QPointF p11(b.left() + (gx + 1) * dx, b.top() + (gy + 1) * dy);
    const QPointF p01(b.left() + gx * dx, b.top() + (gy + 1) * dy);
    const QPointF mid = (p00 + p11) * 0.5;
    if (!boundary.containsPoint(mid, Qt::OddEvenFill)) continue;
    const double z00 = terrainZ(p00) - 0.12, z10 = terrainZ(p10) - 0.12;
    const double z11 = terrainZ(p11) - 0.12, z01 = terrainZ(p01) - 0.12;
    mb.addTri({float(p00.x()), float(p00.y()), float(z00)},
              {float(p10.x()), float(p10.y()), float(z10)},
              {float(p11.x()), float(p11.y()), float(z11)}, groundMat, true);
    mb.addTri({float(p00.x()), float(p00.y()), float(z00)},
              {float(p11.x()), float(p11.y()), float(z11)},
              {float(p01.x()), float(p01.y()), float(z01)}, groundMat, true);
   }
  }
  mb.commit(api, ent, true);

  // Extract 3D vector contour lines (Tag: GA_DuongDongMuc) over DEM surface
  SuEdgeBuilder contourEb;
  summary.contourSegments = extractDemContours(contourEb, boundary, terrainZ);
  if (summary.contourSegments > 0) {
   const SULayerRef tagContours = createTag(QStringLiteral("GA_DuongDongMuc"));
   SUEntitiesRef cEnt{};
   makeGroup(rootEnt, QStringLiteral("GA_DuongDongMuc"), tagContours, &cEnt);
   contourEb.commit(api, cEnt);
  }
 }

 // 6. Classify project features using active GroundAtlas presentation layers
 auto cleanLayers = layers;
 for (auto &l : cleanLayers) l.presentation.remove("shadow");

 const bool hasActivePlot = (plot && plot->active && plot->polygon().size() >= 3);
 const QPolygonF plotPoly = hasActivePlot ? plot->polygon() : QPolygonF{};
 const QRectF plotBounds = hasActivePlot ? plotPoly.boundingRect() : QRectF{};

 SuMeshBuilder greenMb, mergedBuildingsMb, mergedEstimatedMb, mergedClearedMb;
 SuEdgeBuilder floorLinesEb;
 QPainterPath roadsAccum, bridgesAccum, waterAccum, greenAccum;
 roadsAccum.setFillRule(Qt::WindingFill);
 bridgesAccum.setFillRule(Qt::WindingFill);
 waterAccum.setFillRule(Qt::OddEvenFill);
 greenAccum.setFillRule(Qt::WindingFill);
 QColor roadColor("#d2cec6");
 bool sawRoadColor = false;
 double maxRoadWidthSeen = 0.0;
 QColor waterColor = palette.water.isValid() ? palette.water : QColor("#b9d2df");
 if (waterColor.alpha() > 225) waterColor.setAlpha(215);
 bool sawWaterColor = false;
 QColor greenColor = palette.green.isValid() ? palette.green : QColor("#c5d6b8");
 bool sawGreenColor = false;

 SUEntitiesRef buildingsRootEnt{};
 makeGroup(rootEnt, QStringLiteral("GA_CongTrinh"), tagBuildings, &buildingsRootEnt);
 SULayerRef tagEstimated{};
 SUEntitiesRef estimatedRootEnt{};
 SULayerRef tagCleared{};
 SUEntitiesRef clearedRootEnt{};

 struct TreePlacement { QPointF pt; double radiusM; QColor color; };
 QVector<TreePlacement> treePlacements;
 struct GreenPoly { QVector<QPolygonF> rings; QRectF bounds; QColor color; };
 QVector<GreenPoly> greenPolys;
 struct RoadSegment { QPointF a, b; double widthM; bool driveable; bool isBridge; };
 QVector<RoadSegment> roadSegments;
 struct MajorRoadLine { QPolygonF polyline; double widthM; int priority; };
 QVector<MajorRoadLine> majorRoadLines;
 struct BuildingFootprint { QRectF bounds; QPolygonF outer; };
 QVector<BuildingFootprint> buildingFootprints;
 QVector<QPointF> plazaPoints;

 for (int idx = 0; idx < project.features.size(); ++idx) {
  const auto &f = project.features[idx];
  const auto paints = featurePaints(f, cleanLayers, diagram);
  if (paints.isEmpty() || f.rings.isEmpty()) continue;
  const auto &top = paints.last();
  const QColor color = compositePaints(paints);
  const QPointF cen = f.bounds().center();
  const double tz = terrainZ(cen);
  const double blockZ = tz + curbHeightM;

  if (top.kind == Geometry::Polygon) {
   if (matchesLayer(f, "buildings")) {
    const uint32_t bh = spatialHash(cen.x(), cen.y(), uint32_t(idx + 17));
    bool isEstimated = false;
    double h = f.knownHeight() ? f.height : 0.0;
    if (options.antiZFighting && h < 1.2) {
     // Estimate realistic context height instead of emitting coplanar flat h=0 paper footprints!
     const double a = f.area();
     const double baseEst = (a < 55.0) ? 6.8 : ((a < 140.0) ? 10.2 : ((a < 320.0) ? 13.6 : 17.0));
     const double jitter = (double(bh % 9u) - 4.0) * 0.12;
     h = std::max(3.6, baseEst + jitter);
     isEstimated = true;
    } else if (options.antiZFighting && h >= 1.2) {
     // Tiny +-1.5 cm height micro-dedup eliminates coplanar roof flicker between overlapping OSM building/part footprints
     h += (double(bh % 7u) - 3.0) * 0.005;
    }

    const bool insidePlot = hasActivePlot && plotBounds.contains(cen) && plotPoly.containsPoint(cen, Qt::OddEvenFill);

    // Embed building base strictly below +0.15 m sidewalk top (Z = 0.00 m) -> ZERO coplanar Z-fighting with GA_ViaHe!
    double baseZ = options.antiZFighting ? 0.0 : blockZ;
    double datumZ = blockZ;
    if (useDem && !f.rings[0].isEmpty()) {
     double minZ = tz, sumZ = tz;
     int cntZ = 1;
     for (const auto &v : f.rings[0]) {
      const double vz = terrainZ(v);
      minZ = std::min(minZ, vz);
      sumZ += vz;
      ++cntZ;
     }
     datumZ = sumZ / double(cntZ);
     baseZ = minZ - 1.5;
    }
    const double topZ = datumZ + h;

    // Micro-inset outer ring by 1.5 cm when antiZFighting is enabled -> eliminates coplanar party-wall flicker between rowhouses!
    QVector<QPolygonF> bldRings = f.rings;
    if (options.antiZFighting && bldRings.size() == 1) {
     bldRings[0] = safeMicroInset(bldRings[0], 0.015);
    }

    const QColor effectiveCol = insidePlot ? QColor("#d9c6c0") : (isEstimated ? color.lighter(105) : color);
    const SUMaterialRef roofMat = getMat(effectiveCol.darker(103), insidePlot ? QStringLiteral("Plaster_Demolish_Roof") : QStringLiteral("Plaster_Roof"));
    const SUMaterialRef parapetCapMat = getMat(effectiveCol.lighter(104), insidePlot ? QStringLiteral("Plaster_Demolish_Cap") : QStringLiteral("Plaster_Parapet"));
    const SUMaterialRef wallMat = getMat(effectiveCol.darker(108), insidePlot ? QStringLiteral("Plaster_Demolish_Wall") : QStringLiteral("Plaster_Wall"));

    SUEntitiesRef targetParentEnt = buildingsRootEnt;
    SULayerRef targetTag = tagBuildings;
    SuMeshBuilder *targetMerged = &mergedBuildingsMb;
    if (insidePlot) {
     if (!clearedRootEnt.ptr) {
      tagCleared = createTag(QStringLiteral("GA_HienTrang_GiaiToa"));
      makeGroup(rootEnt, QStringLiteral("GA_HienTrang_GiaiToa"), tagCleared, &clearedRootEnt);
     }
     targetParentEnt = clearedRootEnt;
     targetTag = tagCleared;
     targetMerged = &mergedClearedMb;
     ++summary.clearedPlotBuildings;
    } else if (isEstimated) {
     if (!estimatedRootEnt.ptr) {
      tagEstimated = createTag(QStringLiteral("GA_CongTrinh_UocLuong"));
      makeGroup(rootEnt, QStringLiteral("GA_CongTrinh_UocLuong"), tagEstimated, &estimatedRootEnt);
     }
     targetParentEnt = estimatedRootEnt;
     targetTag = tagEstimated;
     targetMerged = &mergedEstimatedMb;
     ++summary.estimatedBuildings;
    }

    bool builtParapet = false;
    if (options.groupEachBuilding && summary.buildings < 3000) {
     QString bName = f.tags["name"].toString().trimmed();
     if (bName.isEmpty()) {
      bName = insidePlot ? QStringLiteral("GiaiToa_%1").arg(summary.clearedPlotBuildings, 3, 10, QChar('0'))
                         : QStringLiteral("CongTrinh_%1").arg(summary.buildings + 1, 4, 10, QChar('0'));
     }
     SUEntitiesRef bEnt{};
     makeGroup(targetParentEnt, bName, targetTag, &bEnt);
     SuMeshBuilder bMb;
     bMb.addExtrudedBuildingWithParapet(bldRings, baseZ, topZ, roofMat, parapetCapMat, wallMat,
                                        options.architecturalDetails && !insidePlot, &builtParapet);
     bMb.commit(api, bEnt, true);
    } else {
     targetMerged->addExtrudedBuildingWithParapet(bldRings, baseZ, topZ, roofMat, parapetCapMat, wallMat,
                                                  options.architecturalDetails && !insidePlot, &builtParapet);
    }
    if (builtParapet) ++summary.parapetsBuilt;
    // Skip adding floor lines for cleared plot buildings so hiding GA_HienTrang_GiaiToa leaves zero orphan edges!
    if (options.architecturalDetails && !insidePlot && h >= 5.5) {
     double floorH = 3.3;
     const int levelsTag = f.tags["building:levels"].toString().toInt();
     if (levelsTag >= 2 && levelsTag <= 80) {
      floorH = std::clamp(h / double(levelsTag), 2.7, 4.5);
     }
     summary.floorLinesAdded += floorLinesEb.addBuildingFloorLines(bldRings[0], datumZ, topZ, floorH, builtParapet);
    }
    buildingFootprints.append({f.bounds(), f.rings[0]});
    ++summary.buildings;
   } else if (matchesLayer(f, "water")) {
    if (!sawWaterColor) {
     QColor wc = color;
     if (wc.alpha() > 225) wc.setAlpha(215);
     waterColor = wc;
     sawWaterColor = true;
    }
    // Accumulate water via OddEvenFill per feature so lake islands (e.g. Thap Rua / Den Ngoc Son) stay crisp holes!
    QPainterPath featWater;
    featWater.setFillRule(Qt::OddEvenFill);
    bool addedRing = false;
    for (const auto &r : f.rings) {
     const QPolygonF cr = cleanPolygonRing(r);
     if (cr.size() >= 3) {
      featWater.addPolygon(cr);
      featWater.closeSubpath();
      addedRing = true;
     }
    }
    if (addedRing) {
     waterAccum = waterAccum.isEmpty() ? featWater : waterAccum.united(featWater);
    }
   } else if (matchesLayer(f, "green") || matchesLayer(f, "parks")) {
    if (!sawGreenColor) {
     greenColor = color;
     sawGreenColor = true;
    }
    if (useDem) {
     const SUMaterialRef gm = getMat(color, QStringLiteral("Grass_Park"));
     greenMb.addDrapedPolygon(f.rings, [&](const QPointF &p) { return terrainZ(p) + 0.06; }, gm, 16.0);
    } else {
     // Accumulate flat parks/greens into boolean path -> zero overlapping Z-fighting & clipped clean against roads/water!
     QPolygonF cr = cleanPolygonRing(f.rings[0]);
     if (cr.size() >= 3) {
      if (ringArea(cr) < 0.0) std::reverse(cr.begin(), cr.end());
      greenAccum.addPolygon(cr);
      greenAccum.closeSubpath();
     }
    }
    if (f.area() > 140.0) {
     greenPolys.append({f.rings, f.bounds(), color});
     if (f.area() > 250.0) plazaPoints.append(cen);
    }
   } else if (useDem) {
    const SUMaterialRef lm = getMat(color, QStringLiteral("Ground_Landuse"));
    greenMb.addDrapedPolygon(f.rings, [&](const QPointF &p) { return terrainZ(p) + 0.04; }, lm, 18.0);
   }
  } else if (top.kind == Geometry::Line) {
   if (f.tags["natural"].toString() == "tree_row") {
    const auto &pl = f.rings[0];
    for (int i = 0; i + 1 < pl.size(); ++i) {
     const double segL = QLineF(pl[i], pl[i + 1]).length();
     const int n = std::max(1, int(segL / 9.0));
     for (int k = 0; k < n; ++k) {
      const double t = double(k) / n;
      treePlacements.append({pl[i] + (pl[i + 1] - pl[i]) * t, 3.0, QColor("#6d8c68")});
     }
    }
   } else {
    const double rw = lineWidthMetres(f, top.layer, project.site.radius);
    const QString hw = f.tags["highway"].toString();
    const QString br = f.tags["bridge"].toString().toLower();
    const bool isBridge = (!br.isEmpty() && br != "no" && br != "false");
    const bool isFootOnly = (hw == "footway" || hw == "path" || hw == "steps" || hw == "pedestrian" || hw == "cycleway");

    if (rw >= 1.2) {
     if (isBridge && rw >= 2.2) {
      addRoadStrokeToPath(bridgesAccum, f.rings[0], rw + 0.8);
     } else {
      addRoadStrokeToPath(roadsAccum, f.rings[0], rw);
     }
     if (!sawRoadColor || rw > maxRoadWidthSeen) {
      // Pick representative road tone from primary arterial streets; soften pure-white styles to crisp architectural warm-gray asphalt
      QColor rc = color;
      if (rc.lightness() > 236 && palette.paper.lightness() > 220) rc = QColor("#d5d2ca");
      roadColor = rc;
      maxRoadWidthSeen = rw;
      sawRoadColor = true;
     }
    }
    if (options.streetTrees && !isBridge && rw >= 2.8 && f.rings[0].size() >= 2) {
     int prio = 0;
     if (hw == "trunk" || hw == "primary" || hw == "motorway") prio = 4;
     else if (hw == "secondary" || hw == "primary_link") prio = 3;
     else if (hw == "tertiary" || hw == "secondary_link" || rw >= 7.5) prio = 2;
     else if (hw == "residential" || hw == "unclassified" || hw == "road" || rw >= 5.5) prio = 1;
     if (prio > 0) {
      majorRoadLines.append({f.rings[0], rw, prio});
     }
    }
    if (options.includeEntourage && rw >= 2.6) {
     // Only place cars on genuinely wide arterial / collector streets — NEVER inside tight alleys or narrow residential lanes!
     const bool wideHighway = (hw == "motorway" || hw == "trunk" || hw == "primary" ||
                               hw == "secondary" || hw == "tertiary" ||
                               hw == "primary_link" || hw == "secondary_link" || rw >= 7.5);
     const bool driveable = (!isFootOnly && wideHighway && rw >= 4.2);
     const auto &pl = f.rings[0];
     for (int i = 0; i + 1 < pl.size(); ++i) {
      if (QLineF(pl[i], pl[i + 1]).length() >= 18.0) {
       roadSegments.append({pl[i], pl[i + 1], rw, driveable, isBridge});
      }
     }
    }
   }
  } else if (matchesLayer(f, "trees") || f.tags["natural"].toString() == "tree") {
   const QPointF pt = f.rings[0][0];
   const double rad = pointRadiusMetres(f, top.layer, project.site.radius);
   treePlacements.append({pt, rad, color});
  }
 }

 // 6B. Architectural Solid Z-Stack (Zero Coplanar Faces!):
 //   GA_DiaHinh Plinth [-4.20..-0.82 m] | GA_MatNuoc Water [-0.80..-0.55 m] | GA_GiaoThong Roads [-0.80..0.00 m]
 //   GA_ViaHe Curbs & Quays [-0.80..+0.15 m] | GA_Cau Bridges [-0.15..+0.45 m] | GA_CayXanh_Nen Planters [+0.16..+0.25 m]
 QPainterPath mergedRoads;
 if (!roadsAccum.isEmpty()) {
  mergedRoads = roadsAccum.simplified();
  if (!boundaryPath.isEmpty()) mergedRoads = mergedRoads.intersected(boundaryPath);
 }
 QPainterPath mergedBridges;
 if (!bridgesAccum.isEmpty()) {
  mergedBridges = bridgesAccum.simplified();
  if (!boundaryPath.isEmpty()) mergedBridges = mergedBridges.intersected(boundaryPath);
 }
 QPainterPath clippedWater;
 if (!waterAccum.isEmpty()) {
  clippedWater = boundaryPath.isEmpty() ? waterAccum : waterAccum.intersected(boundaryPath);
 }
 {
  const auto roadPolys = painterPathToPolygons(mergedRoads, 0.16);
  const auto bridgePolys = painterPathToPolygons(mergedBridges, 0.16);
  const auto waterPolys = painterPathToPolygons(clippedWater, 0.18);
  const SUMaterialRef roadMat = getMat(roadColor, QStringLiteral("Asphalt_Road"));
  const SUMaterialRef roadEdgeMat = getMat(roadColor.darker(115), QStringLiteral("Asphalt_Road_Edge"));
  const SUMaterialRef bridgeMat = getMat(roadColor.lighter(108), QStringLiteral("Concrete_Bridge"));
  const SUMaterialRef bridgeEdgeMat = getMat(roadColor.darker(120), QStringLiteral("Concrete_Bridge_Edge"));
  const SUMaterialRef waterMat = getMat(waterColor, QStringLiteral("Water_Lake"));
  const SUMaterialRef greenMat = getMat(greenColor, QStringLiteral("Grass_Park"));

  if (!useDem) {
   const bool hasWater = !waterPolys.isEmpty();
   const double blockBaseZ = -0.80;

   // 1) Solid Architectural Maquette Base Plinth (GA_DiaHinh: -4.20 m -> -0.82 m — closed solid block for crisp Section Cuts!)
   if (boundary.size() >= 3) {
    SUEntitiesRef baseEnt{};
    makeGroup(rootEnt, QStringLiteral("GA_DiaHinh"), tagTerrain, &baseEnt);
    SuMeshBuilder baseMb;
    if (options.antiZFighting) {
     baseMb.addExtrudedBuilding({boundary}, -4.20, -0.82, groundMat, plinthMat);
    } else {
     baseMb.addPolygon({boundary}, hasWater ? -0.90 : -0.15, true, groundMat);
    }
    baseMb.commit(api, baseEnt, true);
   }
   // 2) Solid Recessed Water Volume (GA_MatNuoc: -0.80 m -> -0.55 m — zero coplanar overlap with plinth or quays!)
   if (hasWater) {
    SUEntitiesRef waterEnt{};
    makeGroup(rootEnt, QStringLiteral("GA_MatNuoc"), tagWater, &waterEnt);
    SuMeshBuilder wMb;
    for (const auto &wp : waterPolys) {
     if (options.antiZFighting) wMb.addExtrudedBuilding(wp.rings, -0.80, -0.55, waterMat, waterMat);
     else wMb.addPolygon(wp.rings, -0.55, true, waterMat);
    }
    wMb.commit(api, waterEnt, true);
   }
   // 3) Solid Merged Road Corridor Slab (GA_GiaoThong: -0.80 m -> 0.00 m — ZERO intersection seams, real solid depth!)
   if (!roadPolys.isEmpty()) {
    SUEntitiesRef roadEnt{};
    makeGroup(rootEnt, QStringLiteral("GA_GiaoThong"), tagRoads, &roadEnt);
    SuMeshBuilder rMb;
    for (const auto &rp : roadPolys) {
     if (options.antiZFighting) rMb.addExtrudedBuilding(rp.rings, -0.80, 0.0, roadMat, roadEdgeMat);
     else rMb.addPolygon(rp.rings, 0.0, true, roadMat);
    }
    rMb.commit(api, roadEnt, true);
   }
   // 4) Elevated Bridge Decks (GA_Cau: -0.15 m -> +0.45 m — spans cleanly +1.00 m above recessed rivers/lakes!)
   if (!bridgePolys.isEmpty()) {
    const SULayerRef tagBridges = createTag(QStringLiteral("GA_Cau"));
    SUEntitiesRef brEnt{};
    makeGroup(rootEnt, QStringLiteral("GA_Cau"), tagBridges, &brEnt);
    SuMeshBuilder brMb;
    for (const auto &bp : bridgePolys) {
     brMb.addExtrudedBuilding(bp.rings, -0.15, 0.45, bridgeMat, bridgeEdgeMat);
     ++summary.bridgesBuilt;
    }
    brMb.commit(api, brEnt, true);
   }
   // 5) Solid Sidewalk Curbs & Water Quay Embankments (GA_ViaHe = Boundary - MergedRoads - ClippedWater, -0.80 m -> +0.15 m!)
   QPainterPath blocksPath = boundaryPath;
   if (!blocksPath.isEmpty()) {
    if (!mergedRoads.isEmpty()) blocksPath = blocksPath.subtracted(mergedRoads);
    if (!clippedWater.isEmpty()) blocksPath = blocksPath.subtracted(clippedWater);
    const auto blockPolys = painterPathToPolygons(blocksPath, 0.16);
    if (!blockPolys.isEmpty()) {
     SUEntitiesRef curbEnt{};
     makeGroup(rootEnt, QStringLiteral("GA_ViaHe"), tagSidewalk, &curbEnt);
     SuMeshBuilder cMb;
     for (const auto &bp : blockPolys) {
      cMb.addExtrudedBuilding(bp.rings, blockBaseZ, curbHeightM, groundMat, curbMat);
     }
     cMb.commit(api, curbEnt, true);
    }
   }
   // 6) Boolean-Cleaned Raised Park & Lawn Planter Blocks (GA_CayXanh_Nen: +0.16 m -> +0.25 m — ZERO overlap with roads, water or sidewalk!)
   if (!greenAccum.isEmpty()) {
    QPainterPath safeBlocks = blocksPath;
    if (!mergedBridges.isEmpty() && !safeBlocks.isEmpty()) safeBlocks = safeBlocks.subtracted(mergedBridges);
    QPainterPath cleanGreen = greenAccum.simplified();
    cleanGreen.setFillRule(Qt::OddEvenFill);
    if (!safeBlocks.isEmpty()) cleanGreen = cleanGreen.intersected(safeBlocks);
    else if (!boundaryPath.isEmpty()) cleanGreen = cleanGreen.intersected(boundaryPath);
    const auto cleanGreenPolys = painterPathToPolygons(cleanGreen, 0.18);
    for (const auto &gp : cleanGreenPolys) {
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
       verifiedInside = greenAccum.contains((a + b + c) / 3.0);
       break;
      }
     }
     if (verifiedInside) {
      greenMb.addExtrudedBuilding(gp.rings, 0.16, 0.25, greenMat, curbMat);
     }
    }
   }
  } else {
   // 3D DEM mode: drape merged road ribbons smoothly onto terrain elevation (zero floating/sinking on hills!)
   if (!roadPolys.isEmpty()) {
    SUEntitiesRef roadEnt{};
    makeGroup(rootEnt, QStringLiteral("GA_GiaoThong"), tagRoads, &roadEnt);
    SuMeshBuilder rMb;
    for (const auto &rp : roadPolys) {
     rMb.addDrapedPolygon(rp.rings, [&](const QPointF &p) { return terrainZ(p) + 0.14; }, roadMat, 12.0);
    }
    rMb.commit(api, roadEnt, true);
   }
   if (!bridgePolys.isEmpty()) {
    const SULayerRef tagBridges = createTag(QStringLiteral("GA_Cau"));
    SUEntitiesRef brEnt{};
    makeGroup(rootEnt, QStringLiteral("GA_Cau"), tagBridges, &brEnt);
    SuMeshBuilder brMb;
    for (const auto &bp : bridgePolys) {
     brMb.addDrapedPolygon(bp.rings, [&](const QPointF &p) { return terrainZ(p) + 0.55; }, bridgeMat, 12.0);
     ++summary.bridgesBuilt;
    }
    brMb.commit(api, brEnt, true);
   }
   // Water in 3D DEM: calm lakes stay realistically level at minZ; sloped mountain rivers drape smoothly
   if (!waterPolys.isEmpty()) {
    SUEntitiesRef waterEnt{};
    makeGroup(rootEnt, QStringLiteral("GA_MatNuoc"), tagWater, &waterEnt);
    SuMeshBuilder wMb;
    for (const auto &wp : waterPolys) {
     double minZ = 1e9, maxZ = -1e9;
     for (const auto &pt : wp.rings[0]) {
      const double z = terrainZ(pt);
      minZ = std::min(minZ, z);
      maxZ = std::max(maxZ, z);
     }
     if (std::isfinite(minZ) && (maxZ - minZ) <= 3.5) {
      wMb.addPolygon(wp.rings, minZ + 0.08, true, waterMat);
     } else {
      wMb.addDrapedPolygon(wp.rings, [&](const QPointF &p) { return terrainZ(p) + 0.08; }, waterMat, 14.0);
     }
    }
    wMb.commit(api, waterEnt, true);
   }
  }
 }

 // Vietnam OSM sites often map parks/gardens as polygons without explicit individual tree nodes:
 // organically scatter tree Component Instances inside green polygons when explicit tree points < 25!
 if (treePlacements.size() < 25 && !greenPolys.isEmpty()) {
  constexpr double kStep = 18.0;
  constexpr int kMaxParkTrees = 200;
  for (const auto &gp : greenPolys) {
   if (treePlacements.size() >= kMaxParkTrees) break;
   const QRectF b = gp.bounds;
   const double xStart = std::floor(b.left() / kStep) * kStep + kStep * 0.5;
   const double yStart = std::floor(b.top() / kStep) * kStep + kStep * 0.5;
   for (double y = yStart; y <= b.bottom() && treePlacements.size() < kMaxParkTrees; y += kStep) {
    for (double x = xStart; x <= b.right() && treePlacements.size() < kMaxParkTrees; x += kStep) {
     const uint32_t h = spatialHash(x, y, 53u);
     const QPointF pt(x + (double(h % 100u) / 100.0 - 0.5) * 6.5,
                      y + (double((h >> 8) % 100u) / 100.0 - 0.5) * 6.5);
     if (!gp.rings[0].containsPoint(pt, Qt::OddEvenFill)) continue;
     bool inHole = false;
     for (int ri = 1; ri < gp.rings.size(); ++ri) {
      if (gp.rings[ri].containsPoint(pt, Qt::OddEvenFill)) { inHole = true; break; }
     }
     if (!inHole && (clippedWater.isEmpty() || !clippedWater.contains(pt)) &&
         (mergedRoads.isEmpty() || !mergedRoads.contains(pt)) &&
         (mergedBridges.isEmpty() || !mergedBridges.contains(pt)) &&
         (!hasActivePlot || !plotPoly.containsPoint(pt, Qt::OddEvenFill))) {
      treePlacements.append({pt, 3.2, gp.color.darker(115)});
     }
    }
   }
  }
 }

 auto hitsBuildingAny = [&](const QPointF &pt, double pad = 0.75) -> bool {
  const QPointF offsets[5] = {{0, 0}, {pad, 0}, {-pad, 0}, {0, pad}, {0, -pad}};
  for (const auto &bf : buildingFootprints) {
   if (!bf.bounds.adjusted(-pad - 0.1, -pad - 0.1, pad + 0.1, pad + 0.1).contains(pt)) continue;
   for (const auto &off : offsets) {
    if (bf.outer.containsPoint(pt + off, Qt::OddEvenFill)) return true;
   }
  }
  return false;
 };

 // 6C. Automatic Street-Side Avenue Trees along major sidewalks (universal polish for dense shophouse/suburban sites!)
 if (options.streetTrees && !majorRoadLines.isEmpty()) {
  std::stable_sort(majorRoadLines.begin(), majorRoadLines.end(), [](const MajorRoadLine &a, const MajorRoadLine &b) {
   return a.priority > b.priority;
  });
  constexpr double kSpacingM = 16.5;
  constexpr double kMinTreeDistSq = 11.5 * 11.5;
  constexpr int kMaxTotalTrees = 320;
  constexpr int kMaxStreetTrees = 150;

  auto tooCloseToExisting = [&](const QPointF &pt) -> bool {
   for (const auto &tp : treePlacements) {
    const double dx = tp.pt.x() - pt.x();
    const double dy = tp.pt.y() - pt.y();
    if (dx * dx + dy * dy < kMinTreeDistSq) return true;
   }
   return false;
  };

  for (const auto &mr : majorRoadLines) {
   if (treePlacements.size() >= kMaxTotalTrees || summary.streetTreesAdded >= kMaxStreetTrees) break;
   const auto &pl = mr.polyline;
   double accDist = kSpacingM * 0.5;
   for (int i = 0; i + 1 < pl.size(); ++i) {
    if (treePlacements.size() >= kMaxTotalTrees || summary.streetTreesAdded >= kMaxStreetTrees) break;
    const QPointF d = pl[i + 1] - pl[i];
    const double segLen = std::hypot(d.x(), d.y());
    if (segLen < 0.5) continue;
    const QPointF side(-d.y() / segLen, d.x() / segLen);
    const double lateral = mr.widthM * 0.5 + 1.85;
    double cursor = accDist;
    while (cursor <= segLen && treePlacements.size() < kMaxTotalTrees && summary.streetTreesAdded < kMaxStreetTrees) {
     const QPointF basePt = pl[i] + d * (cursor / segLen);
     for (double sgn : {1.0, -1.0}) {
      if (treePlacements.size() >= kMaxTotalTrees || summary.streetTreesAdded >= kMaxStreetTrees) break;
      const QPointF cand = basePt + side * (lateral * sgn);
      if (!boundaryPath.isEmpty() && !boundaryPath.contains(cand)) continue;
      if (!mergedRoads.isEmpty() && mergedRoads.contains(cand)) continue;
      if (!mergedBridges.isEmpty() && mergedBridges.contains(cand)) continue;
      if (!clippedWater.isEmpty() && clippedWater.contains(cand)) continue;
      if (hasActivePlot && plotPoly.containsPoint(cand, Qt::OddEvenFill)) continue;
      if (hitsBuildingAny(cand, 0.75) || tooCloseToExisting(cand)) continue;
      treePlacements.append({cand, 3.0, QColor("#7ea177")});
      ++summary.streetTreesAdded;
     }
     cursor += kSpacingM;
    }
    accDist = cursor - segLen;
   }
  }
 }

 if (!mergedBuildingsMb.faces.isEmpty()) {
  mergedBuildingsMb.commit(api, buildingsRootEnt, true);
 }
 if (!mergedEstimatedMb.faces.isEmpty() && estimatedRootEnt.ptr) {
  mergedEstimatedMb.commit(api, estimatedRootEnt, true);
 }
 if (!mergedClearedMb.faces.isEmpty() && clearedRootEnt.ptr) {
  mergedClearedMb.commit(api, clearedRootEnt, true);
 }
 if (options.architecturalDetails && !floorLinesEb.edges.isEmpty()) {
  SUEntitiesRef flEnt{};
  makeGroup(rootEnt, QStringLiteral("GA_ChiPhanTang"), tagFloorLines, &flEnt);
  floorLinesEb.commit(api, flEnt);
 }
 if (!greenMb.faces.isEmpty()) {
  SUEntitiesRef ent{};
  makeGroup(rootEnt, QStringLiteral("GA_CayXanh_Nen"), tagGreen, &ent);
  greenMb.commit(api, ent, true);
 }

 // 7. Trees as SketchUp Component Instances (User's Custom 2D/3D .SKP Tree Library OR bundled 29-tree 2D Face-Me catalog!)
 if (!treePlacements.isEmpty() && api.SUComponentDefinitionCreateInstance &&
     api.SUComponentInstanceSetTransform && api.SUEntitiesAddInstance) {
  struct TreeDefEntry {
   SUComponentDefinitionRef def{};
   bool isFaceMe = false;
  };
  QVector<TreeDefEntry> treeDefs;

  // Harmonious 3-tone architectural pastel foliage palette + soft warm-taupe bark (Render-ready naming!)
  const SUMaterialRef pastelBarkMat = getMat(QColor(154, 140, 128, 255), QStringLiteral("Wood_Bark"));
  const QVector<SUMaterialRef> pastelCanopyMats = {
   getMat(QColor(168, 198, 161, 240), QStringLiteral("Foliage_Pastel_Sage")), // #A8C6A1
   getMat(QColor(192, 214, 174, 240), QStringLiteral("Foliage_Pastel_Mint")), // #C0D6AE
   getMat(QColor(145, 179, 143, 240), QStringLiteral("Foliage_Pastel_Moss"))  // #91B38F
  };

  QSet<void *> visitedTreeDefs;
  std::function<void(SUEntitiesRef, int)> restyleTreeForPastel = [&](SUEntitiesRef ent, int depth) {
   if (!ent.ptr || depth > 8) return;
   if (api.SUEntitiesGetNumFaces && api.SUEntitiesGetFaces &&
       api.SUFaceSetFrontMaterial && api.SUFaceSetBackMaterial) {
    size_t nf = 0;
    if (api.SUEntitiesGetNumFaces(ent, &nf) == 0 && nf > 0) {
     QVector<SUFaceRef> faces(static_cast<qsizetype>(nf));
     size_t got = 0;
     if (api.SUEntitiesGetFaces(ent, nf, faces.data(), &got) == 0) {
      for (size_t i = 0; i < got; ++i) {
       bool isTrunk = false;
       if (api.SUFaceGetFrontMaterial && api.SUMaterialGetColor) {
        SUMaterialRef fm{};
        if (api.SUFaceGetFrontMaterial(faces[int(i)], &fm) == 0 && fm.ptr) {
         SUColor c{128, 128, 128, 255};
         if (api.SUMaterialGetColor(fm, &c) == 0) {
          const int r = c.red, g = c.green, b = c.blue;
          isTrunk = (r >= g - 4) && (r >= b - 4) && ((r - b) <= 78) && (g < 148) && (b < 140);
         }
        }
       }
       // Trunks get muted architectural taupe bark; canopies clear to Default material so each instance inherits 1 of 3 pastel tones!
       const SUMaterialRef targetMat = isTrunk ? pastelBarkMat : SUMaterialRef{};
       api.SUFaceSetFrontMaterial(faces[int(i)], targetMat);
       api.SUFaceSetBackMaterial(faces[int(i)], targetMat);
      }
     }
    }
   }
   if (api.SUEntitiesGetNumGroups && api.SUEntitiesGetGroups && api.SUGroupGetEntities) {
    size_t ng = 0;
    if (api.SUEntitiesGetNumGroups(ent, &ng) == 0 && ng > 0) {
     QVector<SUGroupRef> groups(static_cast<qsizetype>(ng));
     size_t got = 0;
     if (api.SUEntitiesGetGroups(ent, ng, groups.data(), &got) == 0) {
      for (size_t i = 0; i < got; ++i) {
       if (api.SUGroupToDrawingElement && api.SUDrawingElementSetMaterial) {
        api.SUDrawingElementSetMaterial(api.SUGroupToDrawingElement(groups[int(i)]), SUMaterialRef{});
       }
       SUEntitiesRef ge{};
       if (api.SUGroupGetEntities(groups[int(i)], &ge) == 0 && ge.ptr) {
        restyleTreeForPastel(ge, depth + 1);
       }
      }
     }
    }
   }
   if (api.SUEntitiesGetNumInstances && api.SUEntitiesGetInstances &&
       api.SUComponentInstanceGetDefinition && api.SUComponentDefinitionGetEntities) {
    size_t ni = 0;
    if (api.SUEntitiesGetNumInstances(ent, &ni) == 0 && ni > 0) {
     QVector<SUComponentInstanceRef> insts(static_cast<qsizetype>(ni));
     size_t got = 0;
     if (api.SUEntitiesGetInstances(ent, ni, insts.data(), &got) == 0) {
      for (size_t i = 0; i < got; ++i) {
       if (api.SUComponentInstanceToDrawingElement && api.SUDrawingElementSetMaterial) {
        api.SUDrawingElementSetMaterial(api.SUComponentInstanceToDrawingElement(insts[int(i)]), SUMaterialRef{});
       }
       SUComponentDefinitionRef subDef{};
       if (api.SUComponentInstanceGetDefinition(insts[int(i)], &subDef) == 0 && subDef.ptr &&
           !visitedTreeDefs.contains(subDef.ptr)) {
        visitedTreeDefs.insert(subDef.ptr);
        SUEntitiesRef subEnt{};
        if (api.SUComponentDefinitionGetEntities(subDef, &subEnt) == 0 && subEnt.ptr) {
         restyleTreeForPastel(subEnt, depth + 1);
        }
       }
      }
     }
    }
   }
  };

  auto registerLoadedTreeDef = [&](SUComponentDefinitionRef def) {
   if (!def.ptr) return;
   // Check if this .skp file is a multi-tree catalog sheet (e.g. Component_38.skp with 29 child tree components!)
   QVector<SUComponentDefinitionRef> extracted;
   if (api.SUComponentDefinitionGetEntities && api.SUEntitiesGetNumInstances &&
       api.SUEntitiesGetInstances && api.SUComponentInstanceGetDefinition) {
    SUEntitiesRef rootDefEnt{};
    if (api.SUComponentDefinitionGetEntities(def, &rootDefEnt) == 0 && rootDefEnt.ptr) {
     size_t nInst = 0;
     if (api.SUEntitiesGetNumInstances(rootDefEnt, &nInst) == 0 && nInst >= 2) {
      QVector<SUComponentInstanceRef> insts(static_cast<qsizetype>(nInst));
      size_t got = 0;
      if (api.SUEntitiesGetInstances(rootDefEnt, nInst, insts.data(), &got) == 0) {
       QSet<void *> seenPtrs;
       for (size_t i = 0; i < got; ++i) {
        SUComponentDefinitionRef childDef{};
        if (api.SUComponentInstanceGetDefinition(insts[int(i)], &childDef) != 0 || !childDef.ptr) continue;
        if (seenPtrs.contains(childDef.ptr)) continue;
        SUEntitiesRef childEnt{};
        size_t cf = 0;
        if (api.SUComponentDefinitionGetEntities(childDef, &childEnt) == 0 && childEnt.ptr &&
            api.SUEntitiesGetNumFaces && api.SUEntitiesGetNumFaces(childEnt, &cf) == 0 && cf > 0) {
         seenPtrs.insert(childDef.ptr);
         extracted.append(childDef);
        }
       }
      }
     }
    }
   }
   if (extracted.isEmpty()) extracted.append(def);

   for (const auto &td : extracted) {
    bool isFaceMe = false;
    if (api.SUComponentDefinitionGetBehavior) {
     SUComponentBehavior beh{};
     if (api.SUComponentDefinitionGetBehavior(td, &beh) == 0) {
      isFaceMe = beh.always_face_camera;
     }
    }
    if (options.pastelTreeColors && api.SUComponentDefinitionGetEntities) {
     SUEntitiesRef tEnt{};
     if (api.SUComponentDefinitionGetEntities(td, &tEnt) == 0 && tEnt.ptr) {
      restyleTreeForPastel(tEnt, 0);
     }
    }
    treeDefs.append({td, isFaceMe});
    ++summary.customTreeDefsLoaded;
   }
  };

  QString effectiveTreeLib = options.treeLibraryPath.trimmed();
  if (effectiveTreeLib.isEmpty()) {
   const QString bundled2d = appDataPath(QStringLiteral("skp-library/trees_2d.skp"));
   if (QFileInfo::exists(bundled2d)) effectiveTreeLib = bundled2d;
  }

  const QStringList customTreeFiles = scanSkpLibraryFiles(effectiveTreeLib, 24);
  for (const QString &tf : customTreeFiles) {
   SUComponentDefinitionRef def{};
   const QByteArray u8 = QDir::toNativeSeparators(tf).toUtf8();
   int loadStatus = 0;
   int res = -1;
   if (api.SUModelLoadDefinitionWithStatus) {
    res = api.SUModelLoadDefinitionWithStatus(model, u8.constData(), &def, &loadStatus);
   } else if (api.SUModelLoadDefinition) {
    res = api.SUModelLoadDefinition(model, u8.constData(), &def);
   }
   if (res == 0 && def.ptr) {
    registerLoadedTreeDef(def);
   }
  }
  if (treeDefs.isEmpty()) {
   const SUMaterialRef leafMat = options.pastelTreeColors ? SUMaterialRef{} : getMat(treePlacements.first().color.isValid() ? treePlacements.first().color : QColor("#6d8c68"), QStringLiteral("GA_Leaf"));
   const SUComponentDefinitionRef builtIn = createDefaultTreeComponent(api, model, pastelBarkMat, leafMat);
   if (builtIn.ptr) treeDefs.append({builtIn, false});
  }

  if (!treeDefs.isEmpty()) {
   SUEntitiesRef treesGroupEnt{};
   makeGroup(rootEnt, QStringLiteral("GA_CayXanh"), tagTrees, &treesGroupEnt);
   const double baseScale = std::clamp(options.treeScale, 0.05, 25.0);
   for (const auto &tp : treePlacements) {
    const uint32_t h = spatialHash(tp.pt.x(), tp.pt.y(), 11u);
    const auto &entry = treeDefs[int(h % uint32_t(treeDefs.size()))];
    SUComponentInstanceRef inst{};
    if (api.SUComponentDefinitionCreateInstance(entry.def, &inst) != 0 || !inst.ptr) continue;
    // Never rotate Face-Me 2D trees around Z so they always face the SketchUp camera cleanly!
    const double yaw = (!entry.isFaceMe && options.randomTreeRotation) ? double(h % 360u) : 0.0;
    const double jitter = 0.86 + double((h >> 8) % 33u) * 0.01;
    const double sc = baseScale * jitter;
    const SUTransformation xform = makeSuTransform(tp.pt.x(), tp.pt.y(), terrainZ(tp.pt) + curbHeightM, yaw, sc);
    api.SUComponentInstanceSetTransform(inst, &xform);
    if (api.SUComponentInstanceToDrawingElement) {
     const SUDrawingElementRef elem = api.SUComponentInstanceToDrawingElement(inst);
     if (tagTrees.ptr && api.SUDrawingElementSetLayer) {
      api.SUDrawingElementSetLayer(elem, tagTrees);
     }
     if (options.pastelTreeColors && api.SUDrawingElementSetMaterial && !pastelCanopyMats.isEmpty()) {
      const SUMaterialRef pMat = pastelCanopyMats[int((h >> 16) % uint32_t(pastelCanopyMats.size()))];
      if (pMat.ptr) api.SUDrawingElementSetMaterial(elem, pMat);
     }
    }
    if (api.SUEntitiesAddInstance(treesGroupEnt, inst, nullptr) == 0) {
     ++summary.treesInstanced;
    }
   }
  }
 }

 // 8. Low-Poly Cars (GA_XeCo) & Scale People / Entourage (GA_Nguoi_TienIch)
 // Supports user's custom .skp library/catalog sheets OR sleek built-in architectural low-poly cars & scale figures!
 if (options.includeEntourage && api.SUComponentDefinitionCreateInstance &&
     api.SUComponentInstanceSetTransform && api.SUEntitiesAddInstance) {
  struct EntourageDefEntry {
   SUComponentDefinitionRef def{};
   bool isFaceMe = false;
   bool isBuiltIn = false;
  };
  QVector<EntourageDefEntry> vehicleDefs, peopleDefs;

  auto unwrapCatalogDefs = [&](SUComponentDefinitionRef def) -> QVector<EntourageDefEntry> {
   QVector<SUComponentDefinitionRef> rawDefs;
   if (api.SUComponentDefinitionGetEntities && api.SUEntitiesGetNumInstances &&
       api.SUEntitiesGetInstances && api.SUComponentInstanceGetDefinition) {
    SUEntitiesRef rEnt{};
    if (api.SUComponentDefinitionGetEntities(def, &rEnt) == 0 && rEnt.ptr) {
     size_t nInst = 0;
     if (api.SUEntitiesGetNumInstances(rEnt, &nInst) == 0 && nInst >= 2) {
      QVector<SUComponentInstanceRef> insts(static_cast<qsizetype>(nInst));
      size_t got = 0;
      if (api.SUEntitiesGetInstances(rEnt, nInst, insts.data(), &got) == 0) {
       QSet<void *> seen;
       for (size_t i = 0; i < got; ++i) {
        SUComponentDefinitionRef cd{};
        if (api.SUComponentInstanceGetDefinition(insts[int(i)], &cd) != 0 || !cd.ptr || seen.contains(cd.ptr)) continue;
        SUEntitiesRef ce{};
        size_t cf = 0;
        if (api.SUComponentDefinitionGetEntities(cd, &ce) == 0 && ce.ptr &&
            api.SUEntitiesGetNumFaces && api.SUEntitiesGetNumFaces(ce, &cf) == 0 && cf > 0) {
         seen.insert(cd.ptr);
         rawDefs.append(cd);
        }
       }
      }
     }
    }
   }
   if (rawDefs.isEmpty()) rawDefs.append(def);
   QVector<EntourageDefEntry> out;
   for (const auto &d : rawDefs) {
    bool fm = false;
    if (api.SUComponentDefinitionGetBehavior) {
     SUComponentBehavior beh{};
     if (api.SUComponentDefinitionGetBehavior(d, &beh) == 0) fm = beh.always_face_camera;
    }
    out.append({d, fm, false});
   }
   return out;
  };

  auto loadSkpCatalogInto = [&](const QString &libPath, QVector<EntourageDefEntry> &target, bool autoSplitByName,
                                QVector<EntourageDefEntry> *altVehTarget = nullptr) {
   const QRegularExpression vehRx(QStringLiteral("(car|xe|oto|suv|sedan|bus|truck|van|taxi|bike|moto|vehicle)"), QRegularExpression::CaseInsensitiveOption);
   for (const QString &ef : scanSkpLibraryFiles(libPath, 24)) {
    SUComponentDefinitionRef def{};
    const QByteArray u8 = QDir::toNativeSeparators(ef).toUtf8();
    int loadStatus = 0;
    int res = -1;
    if (api.SUModelLoadDefinitionWithStatus) res = api.SUModelLoadDefinitionWithStatus(model, u8.constData(), &def, &loadStatus);
    else if (api.SUModelLoadDefinition) res = api.SUModelLoadDefinition(model, u8.constData(), &def);
    if (res != 0 || !def.ptr) continue;
    const auto entries = unwrapCatalogDefs(def);
    const bool isVeh = autoSplitByName && vehRx.match(QFileInfo(ef).completeBaseName()).hasMatch();
    auto &dest = (isVeh && altVehTarget) ? *altVehTarget : target;
    for (const auto &e : entries) {
     dest.append(e);
     ++summary.customEntourageDefsLoaded;
    }
   }
  };

  // Load user's custom car library (or bundled skp-library/cars.skp if installed)
  QString effVehLib = options.vehicleLibraryPath.trimmed();
  if (effVehLib.isEmpty()) {
   const QString bCars = appDataPath(QStringLiteral("skp-library/cars.skp"));
   if (QFileInfo::exists(bCars)) effVehLib = bCars;
  }
  if (!effVehLib.isEmpty()) loadSkpCatalogInto(effVehLib, vehicleDefs, false);

  // Load user's custom people/entourage library (or bundled skp-library/people.skp if installed)
  QString effEntLib = options.entourageLibraryPath.trimmed();
  if (effEntLib.isEmpty()) {
   const QString bPpl = appDataPath(QStringLiteral("skp-library/people.skp"));
   if (QFileInfo::exists(bPpl)) effEntLib = bPpl;
  }
  if (!effEntLib.isEmpty()) loadSkpCatalogInto(effEntLib, peopleDefs, true, &vehicleDefs);

  // Harmonious architectural car paint palette (applied to Default-material body faces on built-in & bundled cars.skp!)
  const QVector<SUMaterialRef> carPaintMats = {
   getMat(QColor(240, 241, 243), QStringLiteral("CarPaint_WhitePearl")),
   getMat(QColor(200, 205, 212), QStringLiteral("CarPaint_Silver")),
   getMat(QColor(108, 127, 146), QStringLiteral("CarPaint_SlateBlue")),
   getMat(QColor(207, 199, 186), QStringLiteral("CarPaint_Champagne")),
   getMat(QColor(93,  98,  106), QStringLiteral("CarPaint_Graphite")),
   getMat(QColor(123, 145, 144), QStringLiteral("CarPaint_SageTeal")),
   getMat(QColor(143, 80,  84),  QStringLiteral("CarPaint_Burgundy"))
  };
  const QVector<SUMaterialRef> figureMats = {
   getMat(QColor(88, 92, 98), QStringLiteral("Figure_Charcoal")),
   getMat(QColor(140, 135, 128), QStringLiteral("Figure_WarmGray")),
   getMat(QColor(186, 177, 165), QStringLiteral("Figure_Sand")),
   getMat(QColor(112, 124, 136), QStringLiteral("Figure_Slate"))
  };

  if (vehicleDefs.isEmpty()) {
   const SUMaterialRef carGlass = getMat(QColor(46, 58, 70, 235), QStringLiteral("Glass_Car"));
   const SUMaterialRef carTire = getMat(QColor(46, 46, 50), QStringLiteral("Rubber_Tire"));
   const SUComponentDefinitionRef sedan = createLowPolyCarComponent(api, model, "GA_Car_Sedan", false, carGlass, carTire);
   const SUComponentDefinitionRef suv = createLowPolyCarComponent(api, model, "GA_Car_SUV", true, carGlass, carTire);
   if (sedan.ptr) vehicleDefs.append({sedan, false, true});
   if (suv.ptr) vehicleDefs.append({suv, false, true});
  }
  if (peopleDefs.isEmpty()) {
   const SUComponentDefinitionRef pStand = createLowPolyPersonComponent(api, model, "GA_Person_Stand", 1.72, false);
   const SUComponentDefinitionRef pWalk = createLowPolyPersonComponent(api, model, "GA_Person_Walk", 1.66, true);
   if (pStand.ptr) peopleDefs.append({pStand, false, true});
   if (pWalk.ptr) peopleDefs.append({pWalk, false, true});
  }

  const double eScale = std::clamp(options.entourageScale, 0.05, 25.0);

  // 8A. Scatter Low-Poly Cars strictly on wide arterial roads & bridges (4-corner clearance check -> zero cars in tight alleys!)
  if (!vehicleDefs.isEmpty() && !roadSegments.isEmpty()) {
   SUEntitiesRef carsGroupEnt{};
   makeGroup(rootEnt, QStringLiteral("GA_XeCo"), tagCars, &carsGroupEnt);
   QVector<QPointF> placedCars;
   constexpr int kMaxCars = 55;
   constexpr double kMinCarDistSq = 20.0 * 20.0;

   auto carFitsCleanly = [&](const QPointF &center, const QPointF &fwd, const QPointF &right, bool isBridge) -> bool {
    const QPointF corners[5] = {
     center,
     center + fwd * 2.25 + right * 0.90,
     center + fwd * 2.25 - right * 0.90,
     center - fwd * 2.25 + right * 0.90,
     center - fwd * 2.25 - right * 0.90
    };
    const QPainterPath &corridor = isBridge ? mergedBridges : mergedRoads;
    for (const auto &c : corners) {
     if (!boundaryPath.isEmpty() && !boundaryPath.contains(c)) return false;
     if (!corridor.isEmpty() && !corridor.contains(c)) return false;
     if (!isBridge && !clippedWater.isEmpty() && clippedWater.contains(c)) return false;
     if (hitsBuildingAny(c, 0.45)) return false;
    }
    return true;
   };

   for (int si = 0; si < roadSegments.size() && summary.carsInstanced < kMaxCars; ++si) {
    const auto &seg = roadSegments[si];
    if (!seg.driveable) continue;
    const QPointF d = seg.b - seg.a;
    const double len = std::hypot(d.x(), d.y());
    if (len < 18.0) continue;
    const QPointF fwd(d.x() / len, d.y() / len);
    const QPointF rightSide(fwd.y(), -fwd.x());
    const double yawDeg = std::atan2(d.y(), d.x()) * 180.0 / M_PI;
    const int nVeh = std::min(3, std::max(1, int(len / 52.0)));

    for (int k = 0; k < nVeh && summary.carsInstanced < kMaxCars; ++k) {
     const double t = (double(k) + 0.5) / double(nVeh);
     const QPointF midPt = seg.a + d * t;
     const double prefLaneOff = (seg.widthM >= 7.5) ? std::clamp(seg.widthM * 0.22, 1.4, 2.5) : 0.85;
     QPointF pt = midPt + rightSide * prefLaneOff;
     bool fits = carFitsCleanly(pt, fwd, rightSide, seg.isBridge);
     if (!fits && seg.widthM < 7.5) {
      // On primary streets drawn slightly narrower in graphic styles (e.g. 4.5 m), center cleanly if full car fits inside corridor
      pt = midPt;
      fits = carFitsCleanly(pt, fwd, rightSide, seg.isBridge);
     }
     if (!fits) continue;

     bool tooClose = false;
     for (const auto &pc : placedCars) {
      const double dx = pc.x() - pt.x(), dy = pc.y() - pt.y();
      if (dx * dx + dy * dy < kMinCarDistSq) { tooClose = true; break; }
     }
     if (tooClose) continue;

     const uint32_t h = spatialHash(pt.x(), pt.y(), 37u);
     const auto &entry = vehicleDefs[int(h % uint32_t(vehicleDefs.size()))];
     SUComponentInstanceRef inst{};
     if (api.SUComponentDefinitionCreateInstance(entry.def, &inst) != 0 || !inst.ptr) continue;
     const double zOff = seg.isBridge ? (useDem ? 0.56 : 0.45) : (useDem ? 0.14 : 0.0);
     const double dirYaw = (h & 1u) ? yawDeg : (yawDeg + 180.0);
     const SUTransformation xform = makeSuTransform(pt.x(), pt.y(), terrainZ(pt) + zOff, dirYaw, eScale);
     api.SUComponentInstanceSetTransform(inst, &xform);
     if (api.SUComponentInstanceToDrawingElement) {
      const SUDrawingElementRef elem = api.SUComponentInstanceToDrawingElement(inst);
      if (tagCars.ptr && api.SUDrawingElementSetLayer) api.SUDrawingElementSetLayer(elem, tagCars);
      // Apply random architectural car paint to Default-material body faces (never overrides glass, tires, rims or custom textures!)
      if (api.SUDrawingElementSetMaterial && !carPaintMats.isEmpty()) {
       const SUMaterialRef cm = carPaintMats[int((h >> 8) % uint32_t(carPaintMats.size()))];
       if (cm.ptr) api.SUDrawingElementSetMaterial(elem, cm);
      }
     }
     if (api.SUEntitiesAddInstance(carsGroupEnt, inst, nullptr) == 0) {
      placedCars.append(pt);
      ++summary.carsInstanced;
      ++summary.entourageInstanced;
     }
    }
   }
  }

  // 8B. Scatter Low-Poly Architectural Scale Figures along sidewalks, parks & plazas (Tag: GA_Nguoi_TienIch)
  if (!peopleDefs.isEmpty()) {
   SUEntitiesRef pplGroupEnt{};
   makeGroup(rootEnt, QStringLiteral("GA_Nguoi_TienIch"), tagPeople, &pplGroupEnt);
   QVector<QPointF> placedPpl;
   constexpr int kMaxPeople = 110;

   auto tryPlacePerson = [&](const QPointF &pt, double yawDeg, double zElevOff, uint32_t salt) -> bool {
    if (summary.peopleInstanced >= kMaxPeople) return false;
    if (!boundaryPath.isEmpty() && !boundaryPath.contains(pt)) return false;
    if (!mergedRoads.isEmpty() && mergedRoads.contains(pt)) return false;
    if (!mergedBridges.isEmpty() && mergedBridges.contains(pt)) return false;
    if (!clippedWater.isEmpty() && clippedWater.contains(pt)) return false;
    if (hasActivePlot && plotPoly.containsPoint(pt, Qt::OddEvenFill)) return false;
    if (hitsBuildingAny(pt, 0.5)) return false;
    const uint32_t h = spatialHash(pt.x(), pt.y(), salt);
    const auto &entry = peopleDefs[int(h % uint32_t(peopleDefs.size()))];
    SUComponentInstanceRef inst{};
    if (api.SUComponentDefinitionCreateInstance(entry.def, &inst) != 0 || !inst.ptr) return false;
    const double finalYaw = entry.isFaceMe ? 0.0 : yawDeg;
    const double sc = eScale * (0.94 + double((h >> 12) % 13u) * 0.01);
    const SUTransformation xform = makeSuTransform(pt.x(), pt.y(), terrainZ(pt) + zElevOff, finalYaw, sc);
    api.SUComponentInstanceSetTransform(inst, &xform);
    if (api.SUComponentInstanceToDrawingElement) {
     const SUDrawingElementRef elem = api.SUComponentInstanceToDrawingElement(inst);
     if (tagPeople.ptr && api.SUDrawingElementSetLayer) api.SUDrawingElementSetLayer(elem, tagPeople);
     if (entry.isBuiltIn && api.SUDrawingElementSetMaterial && !figureMats.isEmpty()) {
      const SUMaterialRef fm = figureMats[int((h >> 6) % uint32_t(figureMats.size()))];
      if (fm.ptr) api.SUDrawingElementSetMaterial(elem, fm);
     }
    }
    if (api.SUEntitiesAddInstance(pplGroupEnt, inst, nullptr) == 0) {
     placedPpl.append(pt);
     ++summary.peopleInstanced;
     ++summary.entourageInstanced;
     return true;
    }
    return false;
   };

   // Sidewalk pedestrians (single + occasional pairs chatting/walking together)
   for (int si = 0; si < roadSegments.size() && summary.peopleInstanced < kMaxPeople; ++si) {
    const auto &seg = roadSegments[si];
    if (seg.isBridge) continue;
    const QPointF d = seg.b - seg.a;
    const double len = std::hypot(d.x(), d.y());
    if (len < 16.0) continue;
    const QPointF side(-d.y() / len, d.x() / len);
    const double walkYaw = std::atan2(d.y(), d.x()) * 180.0 / M_PI;
    const int nP = std::min(2, std::max(1, int(len / 34.0)));
    for (int k = 0; k < nP && summary.peopleInstanced < kMaxPeople; ++k) {
     const double t = (double(k) + 0.35) / double(nP);
     const uint32_t h = spatialHash(seg.a.x() + d.x() * t, seg.a.y() + d.y() * t, 73u);
     const double sgn = (h & 1u) ? 1.0 : -1.0;
     const QPointF pt = seg.a + d * t + side * ((seg.widthM * 0.5 + 1.35) * sgn);
     bool tooClose = false;
     for (const auto &pp : placedPpl) {
      const double dx = pp.x() - pt.x(), dy = pp.y() - pt.y();
      if (dx * dx + dy * dy < 14.0 * 14.0) { tooClose = true; break; }
     }
     if (tooClose) continue;
     if (tryPlacePerson(pt, walkYaw, curbHeightM, 73u)) {
      if ((h % 3u) == 0) {
       // Natural second companion 0.9 m beside
       const QPointF pairPt = pt + QPointF(d.x() / len * 0.65 + side.x() * 0.55 * sgn,
                                           d.y() / len * 0.65 + side.y() * 0.55 * sgn);
       tryPlacePerson(pairPt, walkYaw + 12.0, curbHeightM, 79u);
      }
     }
    }
   }
   // Park & plaza scale figures (on top of +0.25 m raised park lawn in flat mode!)
   const double parkZOff = useDem ? 0.06 : 0.25;
   for (const QPointF &pp : plazaPoints) {
    if (summary.peopleInstanced >= kMaxPeople) break;
    const uint32_t h = spatialHash(pp.x(), pp.y(), 97u);
    if (tryPlacePerson(pp, double(h % 360u), parkZOff, 97u)) {
     tryPlacePerson(pp + QPointF(0.95, 0.45), double((h + 170u) % 360u), parkZOff, 101u);
    }
   }
  }
 }

 // 9. Design Plot Boundary (GA_RanhKhuDat) & Proposed Concept Massing (GA_PhuongAn)
 if (plot && plot->active) {
  const QPolygonF poly = plot->polygon();
  if (poly.size() >= 3) {
   SUEntitiesRef plotEnt{};
   makeGroup(rootEnt, QStringLiteral("GA_RanhKhuDat"), tagPlot, &plotEnt);
   SuMeshBuilder pMb;
   QColor pc = plot->strokeColor.isValid() ? plot->strokeColor : QColor("#e11d48");
   pc.setAlpha(125);
   const double pZ0 = terrainZ(poly.boundingRect().center()) + (useDem ? 0.16 : 0.26);
   pMb.addExtrudedBuilding({poly}, pZ0, pZ0 + 0.08, getMat(pc, QStringLiteral("Plot_Highlight")), getMat(pc.darker(120), QStringLiteral("Plot_Edge")));
   pMb.commit(api, plotEnt, true);
  }
  if (massing && massing->enabled) {
   const auto mm = evaluateMassing(*plot, *massing);
   if (mm.valid) {
    SUEntitiesRef massEnt{};
    makeGroup(rootEnt, QStringLiteral("GA_PhuongAn"), tagMassing, &massEnt);
    SuMeshBuilder mMb;
    const double baseZ = terrainZ(plot->polygon().boundingRect().center()) + (useDem ? 0.0 : 0.0);
    const double datumZ = terrainZ(plot->polygon().boundingRect().center()) + curbHeightM;
    const QColor mc = massing->accentColor.isValid() ? massing->accentColor : QColor("#d2643c");
    const double podTop = datumZ + mm.podiumHeightM;
    if (massing->podiumFloors > 0 && mm.podiumRing.size() >= 3) {
     mMb.addExtrudedBuilding({mm.podiumRing}, baseZ, podTop, getMat(mc.lighter(108), QStringLiteral("Proposal_Podium_Roof")), getMat(mc, QStringLiteral("Proposal_Podium_Wall")));
    }
    if (massing->towerFloors > 0 && mm.towerRing.size() >= 3) {
     const double towBase = (massing->podiumFloors > 0) ? podTop : baseZ;
     const double towTop = (massing->podiumFloors > 0 ? podTop : datumZ) + mm.towerHeightM;
     mMb.addExtrudedBuilding({mm.towerRing}, towBase, towTop, getMat(mc.lighter(118), QStringLiteral("Proposal_Tower_Roof")), getMat(mc.darker(106), QStringLiteral("Proposal_Tower_Wall")));
    }
    mMb.commit(api, massEnt, true);
   }
  }
 }

 // 10. Imported 3D Models currently placed on site (GA_MoHinh3D — at exact transformed X/Y/Z/Yaw!)
 if (models3d && !models3d->isEmpty()) {
  SUEntitiesRef m3dRootEnt{};
  bool createdRoot = false;
  for (const auto &mdl : *models3d) {
   if (!mdl.visible || !mdl.valid()) continue;
   if (!createdRoot) {
    makeGroup(rootEnt, QStringLiteral("GA_MoHinh3D"), tagModels3d, &m3dRootEnt);
    createdRoot = true;
   }
   SUEntitiesRef itemEnt{};
   makeGroup(m3dRootEnt, mdl.name.isEmpty() ? QStringLiteral("MoHinh_3D") : mdl.name, tagModels3d, &itemEnt);
   const double gz = terrainZ({mdl.x, mdl.y}) + curbHeightM;
   const QMatrix4x4 wm = mdl.worldMatrix(gz);
   SuMeshBuilder mb;
   for (int i = 0; i + 2 < mdl.rawTriangles.size(); i += 3) {
    const auto &v0 = mdl.rawTriangles[i];
    const auto &v1 = mdl.rawTriangles[i + 1];
    const auto &v2 = mdl.rawTriangles[i + 2];
    const QVector3D a = wm.map(QVector3D(v0.x, v0.y, v0.z));
    const QVector3D b = wm.map(QVector3D(v1.x, v1.y, v1.z));
    const QVector3D c = wm.map(QVector3D(v2.x, v2.y, v2.z));
    const QColor col = mdl.overrideColor
     ? mdl.tintColor
     : QColor::fromRgbF(std::clamp(v0.r, 0.0f, 1.0f), std::clamp(v0.g, 0.0f, 1.0f),
                        std::clamp(v0.b, 0.0f, 1.0f), std::clamp(v0.a, 0.0f, 1.0f));
    mb.addTri(a, b, c, getMat(col, QStringLiteral("GA_Model3D")), false);
   }
   mb.commit(api, itemEnt, true);
  }
 }

 // 10B. 5 Ready-to-Present Architectural Scenes + Framed Opening Camera
 if (options.includePresetScenes && api.SUCameraCreate && api.SUCameraRelease &&
     api.SUCameraSetOrientation && api.SUCameraSetPerspective) {
  const QPointF focusPt = hasActivePlot ? plotBounds.center() : boundary.boundingRect().center();
  const double cx = focusPt.x(), cy = focusPt.y();
  const double cz = terrainZ(focusPt);
  const double R = std::max(140.0, project.site.radius);

  struct SceneSpec {
   const char *name;
   SUPoint3D eye;
   SUPoint3D target;
   SUVector3D up;
   bool perspective;
   double fovOrOrthoM;
  };
  const QPointF eyeLvlPt(cx - std::min(115.0, R * 0.24), cy - std::min(130.0, R * 0.28));
  const double eyeLvlZ = terrainZ(eyeLvlPt) + curbHeightM + 1.75;
  const SceneSpec specs[5] = {
   {"01_PhoiCanh_TongThe", toSuPoint(cx - R * 0.92, cy - R * 0.92, cz + R * 0.68), toSuPoint(cx, cy, cz + 12.0), {0.0, 0.0, 1.0}, true, 38.0},
   {"02_TrucDo_Isometric", toSuPoint(cx - R * 1.10, cy - R * 1.10, cz + R * 0.90), toSuPoint(cx, cy, cz + 8.0), {0.0, 0.0, 1.0}, false, R * 2.15},
   {"03_MatBang_BongDo",   toSuPoint(cx, cy, cz + R * 2.20),                       toSuPoint(cx, cy, cz),        {0.0, 1.0, 0.0}, false, R * 2.25},
   {"04_GocNhin_MatNguoi", toSuPoint(eyeLvlPt.x(), eyeLvlPt.y(), eyeLvlZ),         toSuPoint(cx, cy, cz + 18.0), {0.0, 0.0, 1.0}, true, 52.0},
   {"05_Diagram_NetTrang", toSuPoint(cx + R * 1.05, cy - R * 1.05, cz + R * 0.85), toSuPoint(cx, cy, cz + 10.0), {0.0, 0.0, 1.0}, false, R * 1.95}
  };

  // Frame the model's opening viewport camera cleanly on Scene 1 (aerial 3/4 view)
  if (api.SUModelGetCamera) {
   SUCameraRef activeCam{};
   if (api.SUModelGetCamera(model, &activeCam) == 0 && activeCam.ptr) {
    api.SUCameraSetPerspective(activeCam, specs[0].perspective);
    if (api.SUCameraSetPerspectiveFrustumFOV) api.SUCameraSetPerspectiveFrustumFOV(activeCam, specs[0].fovOrOrthoM);
    api.SUCameraSetOrientation(activeCam, &specs[0].eye, &specs[0].target, &specs[0].up);
   }
  }

  if (api.SUSceneCreate && api.SUModelAddScenes && api.SUSceneSetName && api.SUSceneSetCamera) {
   QVector<SUSceneRef> sceneRefs;
   sceneRefs.reserve(5);
   for (int i = 0; i < 5; ++i) {
    SUSceneRef sc{};
    if (api.SUSceneCreate(&sc) == 0 && sc.ptr) {
     // Name must be set before SUModelAddScenes so duplicate empty names are not rejected
     api.SUSceneSetName(sc, specs[i].name);
     sceneRefs.append(sc);
    }
   }
   if (!sceneRefs.isEmpty() && api.SUModelAddScenes(model, size_t(sceneRefs.size()), sceneRefs.constData()) == 0) {
    for (int i = 0; i < sceneRefs.size(); ++i) {
     const auto &sp = specs[i];
     SUSceneRef sc = sceneRefs[i];
     SUCameraRef cam{};
     if (api.SUCameraCreate(&cam) == 0 && cam.ptr) {
      api.SUCameraSetPerspective(cam, sp.perspective);
      if (sp.perspective) {
       if (api.SUCameraSetPerspectiveFrustumFOV) api.SUCameraSetPerspectiveFrustumFOV(cam, sp.fovOrOrthoM);
      } else {
       if (api.SUCameraSetOrthographicFrustumHeight) api.SUCameraSetOrthographicFrustumHeight(cam, sp.fovOrOrthoM * kInchesPerMetre);
      }
      api.SUCameraSetOrientation(cam, &sp.eye, &sp.target, &sp.up);
      api.SUSceneSetCamera(sc, cam);
      api.SUCameraRelease(&cam);
     }
     if (api.SUSceneSetUseCamera) api.SUSceneSetUseCamera(sc, true);
     if (api.SUSceneSetUseShadowInfo) api.SUSceneSetUseShadowInfo(sc, true);
     if (api.SUSceneSetUseAxes) api.SUSceneSetUseAxes(sc, true);
     ++summary.scenesCreated;
    }
    if (api.SUSceneActivate) api.SUSceneActivate(sceneRefs[0]);
   }
  }
 }

 // 11. Save binary .SKP cleanly to disk
 QDir().mkpath(QFileInfo(filePath).absolutePath());
 const QByteArray outUtf8 = QDir::toNativeSeparators(QFileInfo(filePath).absoluteFilePath()).toUtf8();
 const int saveRes = api.SUModelSaveToFile(model, outUtf8.constData());
 api.SUModelRelease(&model);

 if (saveRes != 0 || !QFileInfo::exists(filePath)) {
  summary.error = QString::fromUtf8("SketchUpAPI không ghi được tệp .skp (mã lỗi %1).").arg(saveRes);
  if (summaryOut) *summaryOut = summary;
  return false;
 }

 if (options.openAfterExport) {
  const auto apps = detectDccApps();
  if (apps.sketchup.found()) {
   QProcess::startDetached(apps.sketchup.executable, {QDir::toNativeSeparators(QFileInfo(filePath).absoluteFilePath())});
  }
 }

 if (summaryOut) *summaryOut = summary;
 return true;
}

} // namespace ga
