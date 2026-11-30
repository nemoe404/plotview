//! Parses the sample files from the repository and checks the chunking invariants on them.

use plotview_core::parser::{ParseErrorKind, parse_hpgl};
use plotview_core::sender::{MAX_CHUNK_BYTES, build_chunks};
use std::path::PathBuf;

fn sample(name: &str) -> Vec<u8> {
    let path = PathBuf::from(env!("CARGO_MANIFEST_DIR"))
        .join("..")
        .join("samples")
        .join(name);
    std::fs::read(&path).unwrap_or_else(|e| panic!("cannot read {}: {e}", path.display()))
}

#[test]
fn square_is_a_hundred_millimetre_cut() {
    let job = parse_hpgl(&sample("square.plt")).expect("square parses");
    assert_eq!(job.cut_paths.len(), 1);
    let bbox = job.bounding_box;
    assert_eq!(
        (bbox.max_x_mm - bbox.min_x_mm, bbox.max_y_mm - bbox.min_y_mm),
        (100.0, 100.0)
    );
}

#[test]
fn two_shapes_have_two_cuts_and_three_travel_moves() {
    let job = parse_hpgl(&sample("two-shapes.plt")).expect("two-shapes parses");
    assert_eq!(job.cut_paths.len(), 2);
    assert_eq!(job.travel_moves.len(), 3);
}

#[test]
fn broken_sample_is_rejected_with_the_odd_count_offset() {
    let err = parse_hpgl(&sample("broken.plt")).unwrap_err();
    assert_eq!(err.kind, ParseErrorKind::OddCoordinateCount);
    assert_eq!(err.offset, 9);
}

#[test]
fn big_sample_has_more_than_fifty_thousand_cut_segments_and_chunks_cleanly() {
    let job = parse_hpgl(&sample("big.plt")).expect("big parses");
    let segments: usize = job.cut_paths.iter().map(|p| p.points.len() - 1).sum();
    assert!(segments >= 50_000, "only {segments} segments");
    let chunks = build_chunks(&job);
    assert!(
        chunks
            .iter()
            .all(|c| c.len() <= MAX_CHUNK_BYTES && c.ends_with(';'))
    );
    let reparsed = parse_hpgl(chunks.concat().as_bytes()).expect("stream parses");
    let resegments: usize = reparsed.cut_paths.iter().map(|p| p.points.len() - 1).sum();
    assert_eq!(resegments, segments);
}
