#ifndef ROCKMAN_MAP_VISIBILITY_H
#define ROCKMAN_MAP_VISIBILITY_H

/* Screen coordinates after GTE projection are signed 11-bit values. */
static inline int map_edge_separates(int ax, int ay, int bx, int by,
                                     int cx, int cy, int left, int right) {
    int nx = ay - by, ny = bx - ax;
    int side = nx * (cx - ax) + ny * (cy - ay);
    if (!side) return 1;
    if (side < 0) { nx = -nx; ny = -ny; }
    /* The screen corner farthest into the triangle's half-plane. */
    return nx * ((nx > 0 ? right : left) - ax) +
           ny * ((ny > 0 ? 240 : 0) - ay) <= 0;
}

static inline int map_triangle_visible(int ax, int ay, int bx, int by,
                                       int cx, int cy, int wide) {
    int left = wide ? -40 : 0, right = wide ? 360 : 320;
    if ((ax <= left && bx <= left && cx <= left) ||
        (ax >= right && bx >= right && cx >= right) ||
        (ay <= 0 && by <= 0 && cy <= 0) ||
        (ay >= 240 && by >= 240 && cy >= 240)) return 0;
    return !map_edge_separates(ax,ay,bx,by,cx,cy,left,right) &&
           !map_edge_separates(bx,by,cx,cy,ax,ay,left,right) &&
           !map_edge_separates(cx,cy,ax,ay,bx,by,left,right);
}
#endif
