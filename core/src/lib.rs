//! HPGL parsing and chunked sending, with a C ABI in `ffi`.

pub mod ffi;
pub mod parser;
pub mod sender;

/// Plotter units per millimetre.
pub const UNITS_PER_MM: f64 = 40.0;

/// A point in millimetres, Y up (the HPGL orientation).
#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct PointMm {
    pub x_mm: f64,
    pub y_mm: f64,
}

impl PointMm {
    pub fn from_units(point: PointUnits) -> Self {
        Self {
            x_mm: point.x as f64 / UNITS_PER_MM,
            y_mm: point.y as f64 / UNITS_PER_MM,
        }
    }
}

/// A point in exact plotter units.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct PointUnits {
    pub x: i64,
    pub y: i64,
}

/// One pen-down polyline. The exact integer points are kept next to the millimetre points so
/// serializing never depends on float rounding.
#[derive(Debug, Clone, PartialEq)]
pub struct CutPath {
    pub pen: i32,
    pub points: Box<[PointMm]>,
    pub unit_points: Box<[PointUnits]>,
}

/// One pen-up move.
#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct TravelMove {
    pub start: PointMm,
    pub end: PointMm,
}

/// Bounding box of the cut paths only; `valid` is false when there are none.
#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct BoundingBox {
    pub min_x_mm: f64,
    pub min_y_mm: f64,
    pub max_x_mm: f64,
    pub max_y_mm: f64,
    pub valid: bool,
}

impl BoundingBox {
    pub fn empty() -> Self {
        Self {
            min_x_mm: 0.0,
            min_y_mm: 0.0,
            max_x_mm: 0.0,
            max_y_mm: 0.0,
            valid: false,
        }
    }

    pub fn expand(&mut self, point: PointMm) {
        if self.valid {
            self.min_x_mm = self.min_x_mm.min(point.x_mm);
            self.max_x_mm = self.max_x_mm.max(point.x_mm);
            self.min_y_mm = self.min_y_mm.min(point.y_mm);
            self.max_y_mm = self.max_y_mm.max(point.y_mm);
        } else {
            self.min_x_mm = point.x_mm;
            self.max_x_mm = point.x_mm;
            self.min_y_mm = point.y_mm;
            self.max_y_mm = point.y_mm;
            self.valid = true;
        }
    }
}

/// A parsed job: cut paths, travel moves and the cut bounding box.
#[derive(Debug, Clone, PartialEq)]
pub struct PlotJob {
    pub cut_paths: Vec<CutPath>,
    pub travel_moves: Vec<TravelMove>,
    pub bounding_box: BoundingBox,
}
