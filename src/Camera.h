// kawr — orbit camera with screen-to-plane picking. Apache-2.0.
#pragma once

#include "SketchPlane.h"
#include "Vec3.h"

// Spherical orbit camera around the origin. apply() sets the GL projection and
// modelview each frame and caches the transforms so screenToPlane() can
// un-project mouse pixels onto the active sketch plane.
class Camera {
public:
    void apply(int winW, int winH);

    // Un-project a mouse pixel onto `plane`; `out` is PLANE-LOCAL.
    bool screenToPlane(int sx, int sy, const SketchPlane& plane,
                       Vec3& out) const;

    void orbit(double dxPixels, double dyPixels);
    void zoomBy(double factor);

    // Snap to a canonical view (front/right/left/top); keeps the
    // current zoom distance. Pitch clamps like orbit().
    void setView(double yaw, double pitch);

    // |cos| between the view direction and the plane normal — the App
    // gates drawing on it (a glancing ray smears strokes).
    double incidence(const SketchPlane& plane) const;

    Vec3 eye() const;

private:
    double m_yaw = 0.7;
    double m_pitch = 0.7;
    double m_dist = 17.0;

    // Cached during apply() for picking.
    double m_model[16] = {0};
    double m_proj[16] = {0};
    int m_view[4] = {0};
};
