// What the toys lie on: painted once into the lower screen, below the strip.
#ifndef TOY_FLOOR_H
#define TOY_FLOOR_H
enum { FLOOR_CLOTH, FLOOR_MAT, FLOOR_DESK, FLOOR_ROOM, FLOOR_QUILT, FLOORS };
void floor_paint(int kind);     // for one toy in the hand
void floor_box(void);           // the bottom drawer: a wooden frame, lined with the theme's paper
#endif
