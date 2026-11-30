#![forbid(unsafe_code)]

//! Chunked sending of a parsed job. No unsafe code.
//!
//! The stream is serialized from the exact integer points, split into commands of at most
//! `MAX_CHUNK_BYTES`, and packed into chunks that never split a command.

use crate::PlotJob;
use std::io::{self, Write};
use std::sync::atomic::{AtomicBool, Ordering};
use std::time::Duration;

/// Largest number of bytes written to the output in one chunk.
pub const MAX_CHUNK_BYTES: usize = 256;

/// Progress after a chunk has been written.
#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct SendProgress {
    pub bytes_sent: usize,
    pub bytes_total: usize,
    pub chunks_sent: usize,
    pub chunks_total: usize,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum SendOutcome {
    Completed,
    Cancelled,
}

/// Turns a job into HPGL commands, each at most `MAX_CHUNK_BYTES` long. A long polyline becomes
/// several `PD` commands.
pub fn serialize_commands(job: &PlotJob) -> Vec<String> {
    let mut commands = vec!["IN;".to_string()];
    let mut current_pen = None;
    for path in job.cut_paths.iter().filter(|p| p.unit_points.len() >= 2) {
        if current_pen != Some(path.pen) {
            commands.push(format!("SP{};", path.pen));
            current_pen = Some(path.pen);
        }
        let first = path.unit_points[0];
        commands.push(format!("PU{},{};", first.x, first.y));
        let mut command = String::from("PD");
        let mut has_points = false;
        for point in &path.unit_points[1..] {
            let pair = format!("{},{}", point.x, point.y);
            let separator = usize::from(has_points);
            if has_points && command.len() + separator + pair.len() + 1 > MAX_CHUNK_BYTES {
                command.push(';');
                commands.push(std::mem::replace(&mut command, String::from("PD")));
                has_points = false;
            }
            if has_points {
                command.push(',');
            }
            command.push_str(&pair);
            has_points = true;
        }
        if has_points {
            command.push(';');
            commands.push(command);
        }
    }
    commands.push("PU;".to_string());
    commands
}

/// Packs whole commands into chunks of at most `MAX_CHUNK_BYTES`.
pub fn build_chunks(job: &PlotJob) -> Vec<String> {
    let mut chunks = Vec::new();
    let mut current = String::new();
    for command in serialize_commands(job) {
        debug_assert!(command.len() <= MAX_CHUNK_BYTES);
        if !current.is_empty() && current.len() + command.len() > MAX_CHUNK_BYTES {
            chunks.push(std::mem::take(&mut current));
        }
        current.push_str(&command);
    }
    if !current.is_empty() {
        chunks.push(current);
    }
    chunks
}

/// Writes the job chunk by chunk, pausing `chunk_delay` between chunks. The cancel flag is read
/// before the first chunk and after every chunk; on cancel the stream is ended with `PU;` so the
/// knife is lifted.
pub fn send_job<W, F>(
    job: &PlotJob,
    writer: &mut W,
    chunk_delay: Duration,
    cancel: &AtomicBool,
    mut on_progress: F,
) -> io::Result<SendOutcome>
where
    W: Write,
    F: FnMut(SendProgress),
{
    if cancel.load(Ordering::Acquire) {
        writer.write_all(b"PU;")?;
        writer.flush()?;
        return Ok(SendOutcome::Cancelled);
    }
    let chunks = build_chunks(job);
    let chunks_total = chunks.len();
    let bytes_total: usize = chunks.iter().map(String::len).sum();
    let mut bytes_sent = 0;
    for (index, chunk) in chunks.iter().enumerate() {
        writer.write_all(chunk.as_bytes())?;
        writer.flush()?;
        bytes_sent += chunk.len();
        on_progress(SendProgress {
            bytes_sent,
            bytes_total,
            chunks_sent: index + 1,
            chunks_total,
        });
        if cancel.load(Ordering::Acquire) {
            if !chunk.ends_with("PU;") {
                writer.write_all(b"PU;")?;
                writer.flush()?;
            }
            return Ok(SendOutcome::Cancelled);
        }
        if index + 1 < chunks_total && !chunk_delay.is_zero() {
            std::thread::sleep(chunk_delay);
        }
    }
    Ok(SendOutcome::Completed)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::parser::parse_hpgl;

    fn long_job(points: i64) -> PlotJob {
        let mut text = String::from("IN;SP1;PU0,0;PD");
        let list: Vec<String> = (1..=points)
            .map(|i| format!("{},{}", i * 10, (i % 50) * 10))
            .collect();
        text.push_str(&list.join(","));
        text.push_str(";PU;");
        parse_hpgl(text.as_bytes()).expect("generated input parses")
    }

    #[test]
    fn chunks_stay_within_the_limit_and_keep_commands_whole() {
        let job = long_job(500);
        let chunks = build_chunks(&job);
        assert!(chunks.len() > 10);
        for chunk in &chunks {
            assert!(
                chunk.len() <= MAX_CHUNK_BYTES,
                "chunk of {} bytes",
                chunk.len()
            );
            assert!(chunk.ends_with(';'), "chunk ends inside a command: {chunk}");
        }
        let reparsed = parse_hpgl(chunks.concat().as_bytes()).expect("stream parses");
        assert_eq!(reparsed.cut_paths.len(), 1);
        assert_eq!(
            reparsed.cut_paths[0].unit_points,
            job.cut_paths[0].unit_points
        );
    }

    #[test]
    fn extreme_coordinates_round_trip_exactly_within_the_limit() {
        let text = format!(
            "IN;PU{min},{min};PD{max},{max},{min},{max};",
            min = i32::MIN,
            max = i32::MAX
        );
        let job = parse_hpgl(text.as_bytes()).expect("input parses");
        let commands = serialize_commands(&job);
        assert!(commands.iter().all(|c| c.len() <= MAX_CHUNK_BYTES));
        let reparsed = parse_hpgl(commands.concat().as_bytes()).expect("stream parses");
        assert_eq!(
            reparsed.cut_paths[0].unit_points,
            job.cut_paths[0].unit_points
        );
    }

    #[test]
    fn cancel_mid_stream_stops_early_and_lifts_the_knife() {
        let job = long_job(500);
        let cancel = AtomicBool::new(false);
        let mut out = Vec::new();
        let mut last_chunk = 0;
        let outcome = send_job(&job, &mut out, Duration::ZERO, &cancel, |progress| {
            last_chunk = progress.chunks_sent;
            if progress.chunks_sent == 2 {
                cancel.store(true, Ordering::Release);
            }
        })
        .expect("write succeeds");
        assert_eq!(outcome, SendOutcome::Cancelled);
        assert_eq!(last_chunk, 2);
        assert!(out.ends_with(b"PU;"));
        assert!(parse_hpgl(&out).is_ok());
    }

    #[test]
    fn cancel_before_the_first_chunk_writes_only_the_lift() {
        let job = long_job(50);
        let cancel = AtomicBool::new(true);
        let mut out = Vec::new();
        let outcome =
            send_job(&job, &mut out, Duration::ZERO, &cancel, |_| {}).expect("write succeeds");
        assert_eq!(outcome, SendOutcome::Cancelled);
        assert_eq!(out, b"PU;");
    }

    #[test]
    fn an_uncancelled_send_writes_every_chunk() {
        let job = long_job(100);
        let cancel = AtomicBool::new(false);
        let mut out = Vec::new();
        let outcome =
            send_job(&job, &mut out, Duration::ZERO, &cancel, |_| {}).expect("write succeeds");
        assert_eq!(outcome, SendOutcome::Completed);
        assert_eq!(out, build_chunks(&job).concat().into_bytes());
    }
}
