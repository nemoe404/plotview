#ifndef PLOTVIEW_CORE_H
#define PLOTVIEW_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ==========================================================================================
 * Ownership, lifetime and threading rules
 *
 * PlotJob
 *   Returned by plot_parse_hpgl and owned by the caller until plot_job_free (exactly once; NULL is
 *   accepted). A job never changes after parsing, so any number of threads may read it at once.
 *
 * Borrowed views (PlotPolylineView, PlotPoint, PlotSegment arrays)
 *   Returned by the plot_job_* getters. They point into the job's memory, are read-only, are valid
 *   until plot_job_free, and are never freed on their own. An empty list is returned as NULL with
 *   a count of 0.
 *
 * PlotError
 *   A caller-owned struct, zero-initialised before the call. When a function fails and out_err is
 *   not NULL it sets code, byte_offset (parse errors; 0 otherwise) and message (a NUL-terminated
 *   ASCII/UTF-8 string owned by this library). Release it with plot_error_free, which is safe on a
 *   zero-initialised struct and resets it. Do not pass a struct that still holds a message.
 *
 * PlotCancelToken
 *   Created by plot_cancel_token_new, freed by plot_cancel_token_free. plot_cancel_token_cancel is
 *   lock-free and may be called from any thread while a send is running. Do not free the token
 *   while a send that uses it is still running.
 *
 * Callbacks
 *   The progress callback runs on the thread that called plot_job_send_to_file, after each chunk
 *   is written. It must not throw or longjmp across this boundary.
 *
 * Panics
 *   No panic crosses this boundary. A panic inside a call is reported as PLOT_ERR_INTERNAL (or a
 *   NULL / zero result for calls without an error slot).
 *
 * Paths
 *   output_path is a NUL-terminated UTF-8 string.
 * ========================================================================================== */

typedef struct PlotJob PlotJob;
typedef struct PlotCancelToken PlotCancelToken;

typedef struct PlotPoint {
    double x_mm;
    double y_mm;
} PlotPoint;

typedef struct PlotPolylineView {
    const PlotPoint* points;
    size_t len;
    int32_t pen;
} PlotPolylineView;

typedef struct PlotSegment {
    PlotPoint start;
    PlotPoint end;
} PlotSegment;

typedef struct PlotBoundingBox {
    double min_x_mm;
    double min_y_mm;
    double max_x_mm;
    double max_y_mm;
    bool valid; /* false when the job has no cut paths */
} PlotBoundingBox;

typedef enum PlotErrorCode {
    PLOT_ERR_NONE = 0,
    PLOT_ERR_UNKNOWN_COMMAND = 1,
    PLOT_ERR_ODD_COORDINATE_COUNT = 2,
    PLOT_ERR_NUMBER_OUT_OF_RANGE = 3,
    PLOT_ERR_MISSING_SEMICOLON = 4,
    PLOT_ERR_INVALID_SYNTAX = 5,
    PLOT_ERR_IO = 6,
    PLOT_ERR_INVALID_ARGUMENT = 7,
    PLOT_ERR_INTERNAL = 8
} PlotErrorCode;

typedef struct PlotError {
    PlotErrorCode code;
    size_t byte_offset;
    char* message; /* owned by the library; release with plot_error_free */
} PlotError;

typedef enum PlotSendStatus {
    PLOT_SEND_OK = 0,
    PLOT_SEND_CANCELLED = 1,
    PLOT_SEND_ERROR = 2
} PlotSendStatus;

typedef struct PlotSendProgress {
    size_t bytes_sent;
    size_t bytes_total;
    size_t chunks_sent;
    size_t chunks_total;
} PlotSendProgress;

typedef void (*PlotProgressCallback)(PlotSendProgress progress, void* user_data);

/* The version of this API; 0 means the call failed. */
uint32_t plotview_core_version(void);

/* Releases the message of an error and resets the struct. NULL is accepted. */
void plot_error_free(PlotError* err);

/* Parses HPGL bytes. Returns NULL on failure and fills out_err when it is not NULL. */
PlotJob* plot_parse_hpgl(const uint8_t* data, size_t len, PlotError* out_err);
void plot_job_free(PlotJob* job);

/* Borrowed geometry; see the rules above. out_count may be NULL. */
const PlotPolylineView* plot_job_cut_paths(const PlotJob* job, size_t* out_count);
const PlotSegment* plot_job_travel_moves(const PlotJob* job, size_t* out_count);
PlotBoundingBox plot_job_bounding_box(const PlotJob* job);

PlotCancelToken* plot_cancel_token_new(void);
void plot_cancel_token_cancel(const PlotCancelToken* token);
void plot_cancel_token_free(PlotCancelToken* token);

/*
 * Writes the job to output_path in chunks of at most 256 bytes on command boundaries, sleeping
 * chunk_delay_ms between chunks. The token may be NULL. When it is cancelled the send stops after
 * the current chunk (or before the first one), writes "PU;" so the knife lifts, and returns
 * PLOT_SEND_CANCELLED. on_progress may be NULL.
 */
PlotSendStatus plot_job_send_to_file(const PlotJob* job, const char* output_path,
                                     uint32_t chunk_delay_ms, const PlotCancelToken* cancel_token,
                                     PlotProgressCallback on_progress, void* user_data,
                                     PlotError* out_err);

#ifdef __cplusplus
}
#endif

#endif /* PLOTVIEW_CORE_H */
