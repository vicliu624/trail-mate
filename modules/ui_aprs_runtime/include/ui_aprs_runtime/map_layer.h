#pragma once
#include "lvgl.h"
#include <memory>

namespace ui::aprs_runtime
{
// Optional Linux-side layer. Projection comes from the existing map viewport;
// station keys stay typed and never become mesh node IDs or map snapshot IDs.
class MapLayer
{
  public:
    using Project = bool (*)(void*, double, double, lv_point_t&);
    MapLayer(lv_obj_t* parent, void* context, Project project);
    ~MapLayer();
    MapLayer(const MapLayer&) = delete;
    MapLayer& operator=(const MapLayer&) = delete;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace ui::aprs_runtime
