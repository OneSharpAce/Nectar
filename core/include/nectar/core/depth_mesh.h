#pragma once
// Depth meshes from a depth grid (the gallery photos and the girls in 3D):
// a grid of cols x rows points over a picture, each its shift in px for an
// eye at the full 3D slider, row by row.

#include "nectar/platform/gfx.h"

#include <cstdint>
#include <vector>

namespace nectar::core {

// The greedy merge (tools/photo-depth/build_depth.py's, for the depths the
// game makes itself): from each cell not yet covered, row by row, as wide as
// fits, then as tall as fits at that width. Fits: every grid point inside
// lies within `tol` px of the rectangle's own bilinear surface. Out: column,
// row, width, height (cells) a rectangle; together they cover the grid once.
void merge_depth_cells(int cols, int rows, const float* shift, float tol, std::vector<std::uint16_t>* cells);

// The mesh of merged cells: only the grid points some cell's corner uses,
// two triangles a cell; a cell with a smaller neighbour's corner on its edge
// (a T-junction, where a hairline gap would open) is a fan from its centre
// through every such point instead. False when the cells don't fit the grid
// or it needs more than 65535 points.
struct DepthMeshBuild {
    std::vector<gfx::MeshPoint> points;
    std::vector<std::uint16_t> indices; // three a triangle
};
bool build_depth_mesh(int cols, int rows, const float* shift, const std::uint16_t* cells, int cell_count, DepthMeshBuild* out);

} // namespace nectar::core
