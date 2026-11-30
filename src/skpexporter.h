#pragma once
#include "project.h"
#include "scene.h"
#include "section.h"
#include "massing.h"
#include "model3d.h"
#include <QString>
#include <QStringList>
#include <QVector>

namespace ga {

struct SkpExportOptions {
 QString treeLibraryPath;        // Optional: folder containing .skp tree files OR a single .skp tree catalog
 QString vehicleLibraryPath;     // Optional: folder/.skp catalog for low-poly cars (blank = built-in architectural low-poly cars)
 QString entourageLibraryPath;   // Optional: folder/.skp catalog for people/lamps (blank = built-in architectural low-poly people)
 double treeScale = 1.0;         // Global scale multiplier for custom tree components
 double entourageScale = 1.0;    // Global scale multiplier for cars/people/entourage components
 bool randomTreeRotation = true; // Natural 0..360 deg yaw variation for 3D/plan trees (auto-disabled for 2D Face-Me trees)
 bool pastelTreeColors = true;   // Harmonize tree canopies into 3 soft architectural pastel greens randomly per instance
 bool architecturalDetails = true; // Roof parapets (buildings >= 9 m) + toggleable horizontal floor lines (Tag GA_ChiPhanTang)
 bool streetTrees = true;        // Auto-scatter pastel 2D avenue trees along major sidewalks (avoids buildings/roads/water)
 bool antiZFighting = true;      // Solid plinth/curbs/water/planters + embedded building bases + 1.5 cm party-wall gap + estimate h=0 buildings
 bool geoLocationShadows = true; // Bake real site Lat/Lon, TZOffset & active solar shadow time into SketchUp ShadowInfo
 bool includePresetScenes = true;// Create 5 ready-to-present SketchUp Scenes + clean white architectural style
 double solarHour = 15.5;        // Local solar hour for SketchUp shadow preview (default 15:30 golden afternoon)
 int solarDayOfYear = 172;       // Day of year for SketchUp shadow preview (default June 21)
 bool groupEachBuilding = true;  // Put each building in its own SketchUp sub-group for 1-click Push/Pull & delete
 bool includeTerrain = true;     // Include 3D DEM terrain & 3D contour lines when active/provided
 bool includeEntourage = true;   // Scatter low-poly cars (lanes) & scale people (sidewalks/parks) — built-in or custom .skp library
 bool openAfterExport = false;   // Launch SketchUp on the saved .skp file right after export
};

struct SkpExportSummary {
 int buildings = 0;
 int estimatedBuildings = 0;
 int clearedPlotBuildings = 0;
 int parapetsBuilt = 0;
 int floorLinesAdded = 0;
 int bridgesBuilt = 0;
 int contourSegments = 0;
 int treesInstanced = 0;
 int streetTreesAdded = 0;
 int carsInstanced = 0;
 int peopleInstanced = 0;
 int entourageInstanced = 0;
 int scenesCreated = 0;
 int customTreeDefsLoaded = 0;
 int customEntourageDefsLoaded = 0;
 bool shadowInfoConfigured = false;
 QStringList tagsCreated;
 QString error;
};

// Returns true when SketchUpAPI.dll / SketchUpAPI.framework with write symbols is present locally.
bool sketchUpDirectExportAvailable();

// Native binary SketchUp (.skp) exporter using Trimble SketchUp C API:
// - Clean metric units (Metres, Decimal) at exact 1:1 architectural scale
// - Clean Tags & Groups (GA_DiaHinh, GA_MatNuoc, GA_CayXanh_Nen, GA_GiaoThong, GA_CongTrinh,
//   GA_CayXanh, GA_TienIch, GA_RanhKhuDat, GA_PhuongAn, GA_MoHinh3D)
// - True SketchUp n-gon roofs (with courtyard holes) & 4-vertex quad walls (zero triangulated roof shards!)
// - Component Instances for all trees & entourage from the user's own .skp library (2D Face-Me trees, cars, people...)
bool exportSketchUpSkp(const Project &project,
                       const QVector<Layer> &layers,
                       const Palette &palette,
                       const QString &diagram,
                       const QString &filePath,
                       const SkpExportOptions &options = {},
                       const PlotDesign *plot = nullptr,
                       const MassingConfig *massing = nullptr,
                       const TerrainGrid *dem = nullptr,
                       const QVector<ImportedModel3D> *models3d = nullptr,
                       SkpExportSummary *summaryOut = nullptr);

} // namespace ga
