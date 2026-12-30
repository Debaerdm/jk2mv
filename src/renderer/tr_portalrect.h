// tr_portalrect.h -- where a mirror or portal surface is on the screen
//
// The dynamic glow of a mirror or portal view only shows through the portal
// surface: the main view, drawn over it, covers the rest of the screen. The
// glow pass of that view keeps to this rectangle.
//
// No engine dependency, so the unit tests link the real source.

#ifndef TR_PORTALRECT_H
#define TR_PORTALRECT_H

// Pixels around the rectangle: rounding, and samples of multisampled edges.
#define PORTALRECT_MARGIN	2

// The rectangle (x, y, width, height in pixels, y up as GL viewports) of
// the screen covered by the triangles of a surface, from its vertices in
// clip space (x, y, z, w as the projection gives them; numIndexes / 3
// triangles of indexes into them), after the near plane cuts them: only
// what is in front of the viewer. Widened by PORTALRECT_MARGIN and kept
// within the viewport (x, y, width, height). Returns false when nothing of
// the surface is in front of the viewer or in the viewport.
bool	R_PortalScreenRect( const float (*clip)[4], int numVertexes, const unsigned int *indexes, int numIndexes,
			const int viewport[4], int rect[4] );

#endif // TR_PORTALRECT_H
