// kawr — application: owns the scene and drives the GLUT event loop. Apache-2.0.
#pragma once

#include "Camera.h"
#include "ParticleSystem.h"
#include "Sketch.h"
#include "Vec3.h"

// Single application instance. GLUT's C callbacks trampoline into these
// methods (see App.cpp).
class App {
public:
    static App& instance();

    void init(int argc, char** argv);
    void run();

    void display();
    void reshape(int w, int h);
    void mouse(int button, int state, int x, int y);
    void motion(int x, int y);
    void passiveMotion(int x, int y);
    void keyboard(unsigned char key, int x, int y);
    void timer();

private:
    App() {}

    void updateHover(int x, int y);
    void drawGrid() const;
    void drawSnapMarker() const;
    void drawOverlay() const;

    Camera m_camera;
    Sketch m_sketch;
    ParticleSystem m_particles;

    int m_winW = 1024, m_winH = 720;
    int m_mouseButton = -1;
    int m_lastX = 0, m_lastY = 0;
    int m_prevTimeMs = 0;

    // Opening mode: left-click toggles opening marks on shape boundaries
    // (unsewn runs — necklines, hems, cuffs) instead of drawing strokes.
    bool m_openingMode = false;

    Vec3 m_hover;
    bool m_hoverValid = false;
    bool m_hoverWeld = false;

    static constexpr double GRID_EXTENT = 20.0;  // grid half-size in world units
    // Below this view/plane incidence (|cos| between view direction and
    // the active plane's normal) the pick ray is too glancing to draw
    // or mark sanely — such views are inspection-only.
    static constexpr double MIN_DRAW_INCIDENCE = 0.34;
};
