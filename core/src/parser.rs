#![forbid(unsafe_code)]

//! Pure HPGL parsing. No I/O and no unsafe code.
//!
//! The position is kept in exact integer plotter units; millimetres are derived only for output.

use crate::{BoundingBox, CutPath, PlotJob, PointMm, PointUnits, TravelMove};
use std::fmt;

/// Version of the core API reported through the C ABI.
pub fn version() -> u32 {
    1
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ParseErrorKind {
    UnknownCommand,
    OddCoordinateCount,
    NumberOutOfRange,
    MissingSemicolon,
    InvalidSyntax,
}

/// A parse failure with the byte offset it refers to.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ParseError {
    pub offset: usize,
    pub kind: ParseErrorKind,
    pub message: String,
}

impl fmt::Display for ParseError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "byte {}: {}", self.offset, self.message)
    }
}

impl std::error::Error for ParseError {}

fn error(offset: usize, kind: ParseErrorKind, message: impl Into<String>) -> ParseError {
    ParseError {
        offset,
        kind,
        message: message.into(),
    }
}

/// Printable ASCII as itself, every other byte as `0x..`, so error text never holds a raw byte.
fn describe(byte: u8) -> String {
    if byte.is_ascii_graphic() {
        format!("'{}'", byte as char)
    } else {
        format!("0x{byte:02x}")
    }
}

fn describe_at(input: &[u8], pos: usize) -> String {
    input
        .get(pos)
        .map_or_else(|| "end of input".to_string(), |&b| describe(b))
}

struct State {
    pen_down: bool,
    pen: i32,
    position: PointUnits,
    active: Vec<PointUnits>,
    cut_paths: Vec<CutPath>,
    travel_moves: Vec<TravelMove>,
    bounding_box: BoundingBox,
}

impl State {
    fn new() -> Self {
        Self {
            pen_down: false,
            pen: 0,
            position: PointUnits { x: 0, y: 0 },
            active: Vec::new(),
            cut_paths: Vec::new(),
            travel_moves: Vec::new(),
            bounding_box: BoundingBox::empty(),
        }
    }

    fn flush_active(&mut self) {
        if self.active.len() >= 2 {
            let unit_points: Box<[PointUnits]> = std::mem::take(&mut self.active).into();
            let points: Box<[PointMm]> = unit_points
                .iter()
                .copied()
                .map(PointMm::from_units)
                .collect();
            for &point in points.iter() {
                self.bounding_box.expand(point);
            }
            self.cut_paths.push(CutPath {
                pen: self.pen,
                points,
                unit_points,
            });
        } else {
            self.active.clear();
        }
    }

    fn pen_up(&mut self) {
        if self.pen_down {
            self.flush_active();
            self.pen_down = false;
        }
    }

    fn pen_down(&mut self) {
        if !self.pen_down {
            self.pen_down = true;
            self.active.clear();
            self.active.push(self.position);
        }
    }

    fn move_to(&mut self, target: PointUnits) {
        if target == self.position {
            return;
        }
        if self.pen_down {
            self.active.push(target);
        } else {
            self.travel_moves.push(TravelMove {
                start: PointMm::from_units(self.position),
                end: PointMm::from_units(target),
            });
        }
        self.position = target;
    }

    fn initialize(&mut self) {
        self.flush_active();
        self.pen_down = false;
        self.pen = 0;
        self.position = PointUnits { x: 0, y: 0 };
    }

    fn select_pen(&mut self, pen: i32) {
        if self.pen_down && pen != self.pen {
            self.flush_active();
            self.active.push(self.position);
        }
        self.pen = pen;
    }

    fn finish(mut self) -> PlotJob {
        self.flush_active();
        PlotJob {
            cut_paths: self.cut_paths,
            travel_moves: self.travel_moves,
            bounding_box: self.bounding_box,
        }
    }
}

fn skip_whitespace(input: &[u8], pos: &mut usize) {
    while input.get(*pos).is_some_and(u8::is_ascii_whitespace) {
        *pos += 1;
    }
}

fn expect_semicolon(input: &[u8], pos: &mut usize) -> Result<(), ParseError> {
    skip_whitespace(input, pos);
    if input.get(*pos) == Some(&b';') {
        *pos += 1;
        Ok(())
    } else {
        Err(error(
            *pos,
            ParseErrorKind::MissingSemicolon,
            format!("missing ';', found {}", describe_at(input, *pos)),
        ))
    }
}

/// Parses one optionally signed decimal that must fit in 32 bits.
fn parse_number(input: &[u8], pos: &mut usize) -> Result<i32, ParseError> {
    skip_whitespace(input, pos);
    let start = *pos;
    let negative = match input.get(*pos) {
        Some(b'-') => {
            *pos += 1;
            true
        }
        Some(b'+') => {
            *pos += 1;
            false
        }
        _ => false,
    };
    let digits_start = *pos;
    let mut magnitude: i64 = 0;
    while let Some(digit) = input.get(*pos).filter(|b| b.is_ascii_digit()) {
        magnitude = magnitude
            .saturating_mul(10)
            .saturating_add(i64::from(digit - b'0'));
        *pos += 1;
    }
    if *pos == digits_start {
        return Err(error(
            start,
            ParseErrorKind::InvalidSyntax,
            format!("expected a number, found {}", describe_at(input, start)),
        ));
    }
    let value = if negative { -magnitude } else { magnitude };
    i32::try_from(value).map_err(|_| {
        error(
            start,
            ParseErrorKind::NumberOutOfRange,
            "number does not fit in 32 bits",
        )
    })
}

/// Parses `[x,y[,x,y...]];` after a command word. An empty list is allowed.
fn parse_coordinates(
    input: &[u8],
    pos: &mut usize,
    command_offset: usize,
) -> Result<Vec<PointUnits>, ParseError> {
    let mut numbers = Vec::new();
    skip_whitespace(input, pos);
    if input.get(*pos) == Some(&b';') {
        *pos += 1;
        return Ok(Vec::new());
    }
    loop {
        numbers.push(parse_number(input, pos)?);
        skip_whitespace(input, pos);
        match input.get(*pos) {
            Some(b',') => *pos += 1,
            Some(b';') => {
                *pos += 1;
                break;
            }
            Some(&other) => {
                return Err(error(
                    *pos,
                    ParseErrorKind::MissingSemicolon,
                    format!("expected ',' or ';', found {}", describe(other)),
                ));
            }
            None => {
                return Err(error(
                    *pos,
                    ParseErrorKind::MissingSemicolon,
                    "missing ';' before end of input",
                ));
            }
        }
    }
    if numbers.len() % 2 != 0 {
        return Err(error(
            command_offset,
            ParseErrorKind::OddCoordinateCount,
            format!("odd number of coordinates ({})", numbers.len()),
        ));
    }
    Ok(numbers
        .as_chunks::<2>()
        .0
        .iter()
        .map(|&[x, y]| PointUnits {
            x: i64::from(x),
            y: i64::from(y),
        })
        .collect())
}

/// Parses HPGL bytes into a job. Never panics; every failure carries a byte offset.
pub fn parse_hpgl(input: &[u8]) -> Result<PlotJob, ParseError> {
    let mut state = State::new();
    let mut pos = 0;
    loop {
        skip_whitespace(input, &mut pos);
        if pos >= input.len() {
            break;
        }
        let command_offset = pos;
        let (Some(&first), Some(&second)) = (input.get(pos), input.get(pos + 1)) else {
            return Err(error(
                command_offset,
                ParseErrorKind::UnknownCommand,
                format!(
                    "expected a two-letter command, found {}",
                    describe_at(input, pos)
                ),
            ));
        };
        if !first.is_ascii_alphabetic() || !second.is_ascii_alphabetic() {
            return Err(error(
                command_offset,
                ParseErrorKind::UnknownCommand,
                format!("expected a two-letter command, found {}", describe(first)),
            ));
        }
        let word = [first.to_ascii_uppercase(), second.to_ascii_uppercase()];
        pos += 2;
        match &word {
            b"IN" => {
                expect_semicolon(input, &mut pos)?;
                state.initialize();
            }
            b"SP" => {
                skip_whitespace(input, &mut pos);
                let number_offset = pos;
                let pen = if input.get(pos) == Some(&b';') {
                    0
                } else {
                    parse_number(input, &mut pos)?
                };
                if pen < 0 {
                    return Err(error(
                        number_offset,
                        ParseErrorKind::NumberOutOfRange,
                        "pen number must not be negative",
                    ));
                }
                expect_semicolon(input, &mut pos)?;
                state.select_pen(pen);
            }
            b"PU" => {
                let points = parse_coordinates(input, &mut pos, command_offset)?;
                state.pen_up();
                points.into_iter().for_each(|p| state.move_to(p));
            }
            b"PD" => {
                let points = parse_coordinates(input, &mut pos, command_offset)?;
                state.pen_down();
                points.into_iter().for_each(|p| state.move_to(p));
            }
            b"PA" => {
                let points = parse_coordinates(input, &mut pos, command_offset)?;
                points.into_iter().for_each(|p| state.move_to(p));
            }
            _ => {
                return Err(error(
                    command_offset,
                    ParseErrorKind::UnknownCommand,
                    format!(
                        "unknown command '{}{}'",
                        describe_char(word[0]),
                        describe_char(word[1])
                    ),
                ));
            }
        }
    }
    Ok(state.finish())
}

fn describe_char(byte: u8) -> char {
    byte as char
}

#[cfg(test)]
mod tests {
    use super::*;

    fn parse(text: &str) -> PlotJob {
        parse_hpgl(text.as_bytes()).expect("input parses")
    }

    #[test]
    fn reports_api_version_one() {
        assert_eq!(version(), 1);
    }

    #[test]
    fn square_is_one_cut_of_one_hundred_millimetres() {
        let job = parse("IN;SP1;PU0,0;PD4000,0,4000,4000,0,4000,0,0;PU;");
        assert_eq!(job.cut_paths.len(), 1);
        assert_eq!(job.cut_paths[0].pen, 1);
        assert_eq!(job.cut_paths[0].points.len(), 5);
        assert!(job.travel_moves.is_empty());
        let bbox = job.bounding_box;
        assert!(bbox.valid);
        assert_eq!((bbox.min_x_mm, bbox.max_x_mm), (0.0, 100.0));
        assert_eq!((bbox.min_y_mm, bbox.max_y_mm), (0.0, 100.0));
    }

    #[test]
    fn two_shapes_have_travel_between_them() {
        let job = parse(
            "IN;SP1;\nPU400,400;PD2400,400,1400,2132,400,400;\nPU3000,400;PD5000,400,5000,2400,3000,2400,3000,400;PU0,0;",
        );
        assert_eq!(job.cut_paths.len(), 2);
        assert_eq!(job.travel_moves.len(), 3);
        let bbox = job.bounding_box;
        assert_eq!((bbox.min_x_mm, bbox.max_x_mm), (10.0, 125.0));
        assert_eq!((bbox.min_y_mm, bbox.max_y_mm), (10.0, 60.0));
    }

    #[test]
    fn absolute_move_follows_the_current_pen_state() {
        let job = parse("IN;PA400,0;PD;PA800,0;PA800,400;PU;PA0,0;");
        assert_eq!(job.travel_moves.len(), 2);
        assert_eq!(job.cut_paths.len(), 1);
        assert_eq!(job.cut_paths[0].points.len(), 3);
    }

    #[test]
    fn init_resets_position_pen_state_and_pen() {
        let job = parse("IN;SP3;PU100,100;PD200,100;IN;PD;PA40,0;");
        assert_eq!(job.cut_paths.len(), 2);
        assert_eq!(job.cut_paths[1].pen, 0);
        assert_eq!(
            job.cut_paths[1].unit_points.as_ref(),
            [PointUnits { x: 0, y: 0 }, PointUnits { x: 40, y: 0 }]
        );
    }

    #[test]
    fn consecutive_pen_down_commands_continue_one_path() {
        let job = parse("IN;PU0,0;PD40,0;PD40,40;");
        assert_eq!(job.cut_paths.len(), 1);
        assert_eq!(job.cut_paths[0].points.len(), 3);
    }

    #[test]
    fn empty_whitespace_and_travel_only_jobs_have_no_bounding_box() {
        for text in ["", "  \n\t ", "IN;PU400,400;PU800,0;"] {
            let job = parse(text);
            assert!(job.cut_paths.is_empty(), "{text:?}");
            assert!(!job.bounding_box.valid, "{text:?}");
        }
    }

    #[test]
    fn whitespace_between_commands_and_separators_is_ignored() {
        let job = parse("IN ;\n SP 1 ;\r\n PU 0 , 0 ; PD 40 , 0 ;");
        assert_eq!(job.cut_paths.len(), 1);
    }

    #[test]
    fn broken_sample_reports_odd_count_at_the_command_offset() {
        let err = parse_hpgl(b"IN;PU0,0;PD4000,0,4000;ZZ12;").unwrap_err();
        assert_eq!(err.kind, ParseErrorKind::OddCoordinateCount);
        assert_eq!(err.offset, 9);
    }

    #[test]
    fn unknown_command_reports_its_offset() {
        let err = parse_hpgl(b"IN;  ZZ12;").unwrap_err();
        assert_eq!(err.kind, ParseErrorKind::UnknownCommand);
        assert_eq!(err.offset, 5);
    }

    #[test]
    fn number_out_of_range_reports_the_number_offset() {
        let err = parse_hpgl(b"IN;PU999999999999,0;").unwrap_err();
        assert_eq!(err.kind, ParseErrorKind::NumberOutOfRange);
        assert_eq!(err.offset, 5);
    }

    #[test]
    fn negative_pen_is_rejected() {
        let err = parse_hpgl(b"IN;SP-1;").unwrap_err();
        assert_eq!(err.kind, ParseErrorKind::NumberOutOfRange);
        assert_eq!(err.offset, 5);
    }

    #[test]
    fn missing_semicolon_reports_where_it_was_expected() {
        let at_end = parse_hpgl(b"IN;PU0,0").unwrap_err();
        assert_eq!(at_end.kind, ParseErrorKind::MissingSemicolon);
        assert_eq!(at_end.offset, 8);
        let mid_stream = parse_hpgl(b"IN;PU0,0 PD;").unwrap_err();
        assert_eq!(mid_stream.kind, ParseErrorKind::MissingSemicolon);
        assert_eq!(mid_stream.offset, 9);
        let after_init = parse_hpgl(b"IN").unwrap_err();
        assert_eq!(after_init.offset, 2);
    }

    #[test]
    fn binary_input_never_panics_and_errors_hold_no_raw_bytes() {
        let inputs: [&[u8]; 4] = [b"\xff\xfe\x00IN;", b"IN;\x00", b"IN;PU\x00;", b"I"];
        for input in inputs {
            let err = parse_hpgl(input).unwrap_err();
            assert!(!err.message.contains('\0'), "{:?}", err.message);
            assert!(err.message.is_ascii(), "{:?}", err.message);
            assert!(err.offset <= input.len());
        }
    }
}
