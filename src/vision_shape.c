/* quirewise-vision regions, contours, shape algebra, lines and quads. */

#include "vision_internal.h"

#include <stdlib.h>
#include <string.h>

#define QWV_BG_TOUCH 0x80000000u

static const int qwv_dx8[8] = {1, 1, 0, -1, -1, -1, 0, 1};
static const int qwv_dy8[8] = {0, 1, 1, 1, 0, -1, -1, -1};
static const int qwv_dx4[4] = {1, 0, -1, 0};
static const int qwv_dy4[4] = {0, 1, 0, -1};

static size_t qwv_align8(size_t v) { return (v + 7u) & ~(size_t)7u; }

static int qwv_is_foreground(uint8_t value, int invert) {
    return invert ? value == 0u : value != 0u;
}

/* Label foreground (or inverted background) components.  labels must be
 * zeroed by caller; starts may be NULL. */
static uint32_t qwv_label_binary(const QwiView *mask, int conn, int invert,
                                 uint32_t *labels, uint32_t *queue,
                                 uint32_t *starts, QwvDiagnostic *diag,
                                 QwvOperation op) {
    uint32_t label = 0;
    uint32_t x, y;
    size_t count = (size_t)mask->width * mask->height;
    int n = conn == 8 ? 8 : 4;
    const int *dx = conn == 8 ? qwv_dx8 : qwv_dx4;
    const int *dy = conn == 8 ? qwv_dy8 : qwv_dy4;
    for (y = 0; y < mask->height; ++y) {
        const uint8_t *row = (const uint8_t *)mask->data + (size_t)y * mask->stride;
        for (x = 0; x < mask->width; ++x) {
            size_t idx = (size_t)y * mask->width + x;
            size_t head = 0, tail = 0;
            if (!qwv_is_foreground(row[x], invert) || labels[idx] != 0u) continue;
            label++;
            if (label == 0u) return 0u;
            if (starts != NULL) starts[label - 1] = (uint32_t)idx;
            labels[idx] = label;
            queue[tail++] = (uint32_t)idx;
            while (head < tail) {
                uint32_t cur = queue[head++];
                uint32_t cx = cur % mask->width;
                uint32_t cy = cur / mask->width;
                int k;
                for (k = 0; k < n; ++k) {
                    int64_t nx = (int64_t)cx + dx[k];
                    int64_t ny = (int64_t)cy + dy[k];
                    size_t ni;
                    const uint8_t *nrow;
                    if (nx < 0 || ny < 0 || nx >= (int64_t)mask->width ||
                        ny >= (int64_t)mask->height) continue;
                    ni = (size_t)ny * mask->width + (size_t)nx;
                    if (labels[ni] != 0u) continue;
                    nrow = (const uint8_t *)mask->data + (size_t)ny * mask->stride;
                    if (!qwv_is_foreground(nrow[nx], invert)) continue;
                    labels[ni] = label;
                    queue[tail++] = (uint32_t)ni;
                }
            }
        }
    }
    (void)count; (void)diag; (void)op;
    return label;
}

QwvStatus qwv_connected_components(
    const QwiView *src, const QwvComponentsParams *params, uint32_t *labels,
    QwvComponentInfo *components, uint32_t component_capacity,
    QwvComponentsResult *result, const QwiOptions *options,
    QwvDiagnostic *diag) {
    QwvComponentsParams p;
    QwvOpts opts;
    QwvStatus st;
    QwvWorkspaceQuery q;
    QwvDiagnostic qd;
    size_t need = 0, count, i;
    void *ws, *owned = NULL;
    uint32_t *ilabels, *bg, *queue, *adj;
    uint32_t ncomp, nbg, holes = 0;
    if (!qwv_diag_prepare(diag, QWV_OP_CONNECTED_COMPONENTS)) return QWV_ERR_INVALID_ARGUMENT;
    st = qwv_resolve_opts(options, &opts, diag, QWV_OP_CONNECTED_COMPONENTS);
    if (st != QWV_OK) return st;
    st = qwv_validate_src(src, diag, QWV_OP_CONNECTED_COMPONENTS);
    if (st != QWV_OK) return st;
    if (result == NULL) return qwv_fail(diag, QWV_OP_CONNECTED_COMPONENTS, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "components result is required");
    if (params != NULL) p = *params; else qwv_components_params_init(&p);
    if (p.connectivity != QWV_CONNECTIVITY_4 && p.connectivity != QWV_CONNECTIVITY_8) {
        return qwv_fail(diag, QWV_OP_CONNECTED_COMPONENTS, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "connectivity must be 4 or 8");
    }
    count = (size_t)src->width * src->height;
    if (labels != NULL && qwv_points_overlap(labels, count * sizeof(uint32_t), src->data, src->size)) {
        return qwv_fail(diag, QWV_OP_CONNECTED_COMPONENTS, QWV_ERR_ALIAS, QWV_DIAG_ALIAS, 0, 0, 0, 0, 0, "labels overlap source");
    }
    q.operation = QWV_OP_CONNECTED_COMPONENTS; q.width = src->width; q.height = src->height; q.point_count = 0u; q.params = NULL;
    qwv_diagnostic_init(&qd);
    st = qwv_workspace_required(&q, &need, &qd);
    if (st != QWV_OK) return qwv_fail(diag, QWV_OP_CONNECTED_COMPONENTS, QWV_ERR_INTERNAL, QWV_DIAG_INTERNAL, 0, 0, 0, 0, 0, "workspace query failed");
    st = qwv_budget(&opts, src, need, diag, QWV_OP_CONNECTED_COMPONENTS);
    if (st != QWV_OK) return st;
    st = qwv_preflight_cancel(&opts, diag, QWV_OP_CONNECTED_COMPONENTS);
    if (st != QWV_OK) return st;
    ws = qwv_scratch_acquire(&opts, need, &owned, diag, QWV_OP_CONNECTED_COMPONENTS);
    if (ws == NULL) return diag != NULL ? diag->status : QWV_ERR_OUT_OF_MEMORY;
    ilabels = (uint32_t *)ws;
    bg = ilabels + count;
    queue = bg + count;
    memset(ilabels, 0, count * sizeof(uint32_t));
    ncomp = qwv_label_binary(src, p.connectivity == QWV_CONNECTIVITY_8 ? 8 : 4, 0, ilabels, queue, NULL, diag, QWV_OP_CONNECTED_COMPONENTS);
    if (ncomp == 0u && count != 0u) {
        /* all background: not an error */
    }
    if (components != NULL && component_capacity < ncomp) {
        qwv_scratch_release(&opts, owned);
        return qwv_fail(diag, QWV_OP_CONNECTED_COMPONENTS, QWV_ERR_RESOURCE_LIMIT, QWV_DIAG_CAPACITY, 0, ncomp, component_capacity, 0, 0, "component capacity is too small");
    }
    if (components != NULL) {
        uint32_t k;
        for (k = 0; k < ncomp; ++k) {
            components[k].label = k + 1u;
            components[k].x = src->width;
            components[k].y = src->height;
            components[k].width = 0u;
            components[k].height = 0u;
            components[k].pixel_count = 0u;
            components[k].hole_count = 0u;
        }
        for (i = 0; i < count; ++i) {
            uint32_t l = ilabels[i];
            QwvComponentInfo *ci;
            uint32_t cx = (uint32_t)(i % src->width);
            uint32_t cy = (uint32_t)(i / src->width);
            if (l == 0u) continue;
            ci = &components[l - 1u];
            if (cx < ci->x) ci->x = cx;
            if (cy < ci->y) ci->y = cy;
            if (cx > ci->width) ci->width = cx;
            if (cy > ci->height) ci->height = cy;
            ci->pixel_count++;
        }
        for (uint32_t kk = 0; kk < ncomp; ++kk) {
            components[kk].width = components[kk].width - components[kk].x + 1u;
            components[kk].height = components[kk].height - components[kk].y + 1u;
        }
    }
    /* Background components use the opposite adjacency. */
    memset(bg, 0, count * sizeof(uint32_t));
    nbg = qwv_label_binary(src, p.connectivity == QWV_CONNECTIVITY_8 ? 4 : 8, 1, bg, queue, NULL, diag, QWV_OP_CONNECTED_COMPONENTS);
    adj = queue;
    memset(adj, 0, ((size_t)nbg + 1u) * sizeof(uint32_t));
    for (i = 0; i < count; ++i) {
        uint32_t l = bg[i];
        uint32_t cx, cy;
        int k;
        if (l == 0u) continue;
        cx = (uint32_t)(i % src->width); cy = (uint32_t)(i / src->width);
        if (cx == 0u || cy == 0u || cx + 1u == src->width || cy + 1u == src->height) {
            adj[l] |= QWV_BG_TOUCH;
        }
        for (k = 0; k < 4; ++k) {
            int64_t nx = (int64_t)cx + qwv_dx4[k];
            int64_t ny = (int64_t)cy + qwv_dy4[k];
            if (nx < 0 || ny < 0 || nx >= (int64_t)src->width || ny >= (int64_t)src->height) continue;
            {
                uint32_t fl = ilabels[(size_t)ny * src->width + (size_t)nx];
                if (fl != 0u && (adj[l] & 0x7fffffffu) == 0u) adj[l] |= fl;
            }
        }
    }
    for (uint32_t l = 1; l <= nbg; ++l) {
        if ((adj[l] & QWV_BG_TOUCH) == 0u) {
            uint32_t fl = adj[l] & 0x7fffffffu;
            holes++;
            if (components != NULL && fl > 0u && fl <= ncomp) components[fl - 1u].hole_count++;
        }
    }
    if (labels != NULL) memcpy(labels, ilabels, count * sizeof(uint32_t));
    result->component_count = ncomp;
    result->hole_count = holes;
    result->max_label = ncomp;
    qwv_scratch_release(&opts, owned);
    qwv_succeed(diag, QWV_OP_CONNECTED_COMPONENTS, 0u);
    return QWV_OK;
}

/* Trace one outer boundary with Moore neighbour tracing.  Returns 0 on
 * success, -1 if the trace safety limit is exceeded. */
static int qwv_trace_outer(const uint32_t *labels, uint32_t W, uint32_t H,
                           uint32_t label, uint32_t start_x, uint32_t start_y,
                           QwvPoint *out, uint32_t capacity, uint32_t *out_count) {
    uint32_t count = 0;
    uint32_t cx = start_x, cy = start_y;
    int back = 4; /* west of the topmost-leftmost pixel is background */
    size_t steps = 0;
    size_t limit = (size_t)W * H * 8u + 16u;
    for (;;) {
        int found = -1;
        int k;
        for (k = 1; k <= 8; ++k) {
            int dir = (back + k) & 7;
            int64_t nx = (int64_t)cx + qwv_dx8[dir];
            int64_t ny = (int64_t)cy + qwv_dy8[dir];
            if (nx >= 0 && ny >= 0 && nx < (int64_t)W && ny < (int64_t)H &&
                labels[(size_t)ny * W + (size_t)nx] == label) {
                found = dir;
                break;
            }
        }
        if (found < 0) break;
        {
            uint32_t nx = (uint32_t)((int64_t)cx + qwv_dx8[found]);
            uint32_t ny = (uint32_t)((int64_t)cy + qwv_dy8[found]);
            if (nx == start_x && ny == start_y) break;
            if (out != NULL && count < capacity) {
                out[count].x = (double)nx + 0.5;
                out[count].y = (double)ny + 0.5;
            }
            count++;
            cx = nx; cy = ny;
            back = (found + 7) & 7;
        }
        if (++steps > limit) return -1;
    }
    if (out != NULL && capacity > 0u) {
        /* start pixel is always first */
        if (count < capacity) {
            /* shift right by one is done by caller via a temporary start point */
        }
    }
    /* Caller needs the start pixel included; handled below by a small
     * two-pass strategy where start is written by the caller. */
    *out_count = count;
    return 0;
}

QwvStatus qwv_find_contours(
    const QwiView *src, const QwvContourParams *params, QwvPoint *points,
    uint32_t point_capacity, QwvContour *contours,
    uint32_t contour_capacity, QwvContoursResult *result,
    const QwiOptions *options, QwvDiagnostic *diag) {
    QwvContourParams p;
    QwvOpts opts;
    QwvStatus st;
    QwvWorkspaceQuery q;
    QwvDiagnostic qd;
    size_t need = 0, count, i;
    void *ws, *owned = NULL;
    uint32_t *labels, *starts, *queue;
    uint32_t ncomp, total_points = 0;
    int query_mode = points == NULL && contours == NULL;
    if (!qwv_diag_prepare(diag, QWV_OP_FIND_CONTOURS)) return QWV_ERR_INVALID_ARGUMENT;
    st = qwv_resolve_opts(options, &opts, diag, QWV_OP_FIND_CONTOURS);
    if (st != QWV_OK) return st;
    st = qwv_validate_src(src, diag, QWV_OP_FIND_CONTOURS);
    if (st != QWV_OK) return st;
    if (result == NULL) return qwv_fail(diag, QWV_OP_FIND_CONTOURS, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "contours result is required");
    if (params != NULL) p = *params; else qwv_contour_params_init(&p);
    if (p.connectivity != QWV_CONNECTIVITY_4 && p.connectivity != QWV_CONNECTIVITY_8) {
        return qwv_fail(diag, QWV_OP_FIND_CONTOURS, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "connectivity must be 4 or 8");
    }
    count = (size_t)src->width * src->height;
    if (!query_mode && (points == NULL || contours == NULL)) {
        return qwv_fail(diag, QWV_OP_FIND_CONTOURS, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "points and contours must both be supplied or both be NULL");
    }
    if (!query_mode &&
        (qwv_points_overlap(points, (size_t)point_capacity * sizeof(QwvPoint), src->data, src->size) ||
         qwv_points_overlap(contours, (size_t)contour_capacity * sizeof(QwvContour), src->data, src->size))) {
        return qwv_fail(diag, QWV_OP_FIND_CONTOURS, QWV_ERR_ALIAS, QWV_DIAG_ALIAS, 0, 0, 0, 0, 0, "contour output overlaps source");
    }
    q.operation = QWV_OP_FIND_CONTOURS; q.width = src->width; q.height = src->height; q.point_count = 0u; q.params = NULL;
    qwv_diagnostic_init(&qd);
    st = qwv_workspace_required(&q, &need, &qd);
    if (st != QWV_OK) return qwv_fail(diag, QWV_OP_FIND_CONTOURS, QWV_ERR_INTERNAL, QWV_DIAG_INTERNAL, 0, 0, 0, 0, 0, "workspace query failed");
    st = qwv_budget(&opts, src, need, diag, QWV_OP_FIND_CONTOURS);
    if (st != QWV_OK) return st;
    st = qwv_preflight_cancel(&opts, diag, QWV_OP_FIND_CONTOURS);
    if (st != QWV_OK) return st;
    ws = qwv_scratch_acquire(&opts, need, &owned, diag, QWV_OP_FIND_CONTOURS);
    if (ws == NULL) return diag != NULL ? diag->status : QWV_ERR_OUT_OF_MEMORY;
    labels = (uint32_t *)ws;
    starts = labels + count;
    queue = starts + count;
    memset(labels, 0, count * sizeof(uint32_t));
    ncomp = qwv_label_binary(src, p.connectivity == QWV_CONNECTIVITY_8 ? 8 : 4, 0, labels, queue, starts, diag, QWV_OP_FIND_CONTOURS);
    for (uint32_t l = 1; l <= ncomp; ++l) {
        uint32_t seed = starts[l - 1];
        uint32_t sx = seed % src->width, sy = seed / src->width;
        uint32_t pc = 0;
        if (qwv_trace_outer(labels, src->width, src->height, l, sx, sy, NULL, 0u, &pc) != 0) {
            qwv_scratch_release(&opts, owned);
            return qwv_fail(diag, QWV_OP_FIND_CONTOURS, QWV_ERR_RESOURCE_LIMIT, QWV_DIAG_CAPACITY, 0, 0, 0, 0, 0, "contour trace exceeded safety limit");
        }
        total_points += pc + 1u; /* include start pixel */
    }
    if (query_mode) {
        result->contour_count = ncomp;
        result->point_count = total_points;
        result->hole_count = 0u;
        qwv_scratch_release(&opts, owned);
        qwv_succeed(diag, QWV_OP_FIND_CONTOURS, 0u);
        return QWV_OK;
    }
    if (point_capacity < total_points || contour_capacity < ncomp) {
        qwv_scratch_release(&opts, owned);
        return qwv_fail(diag, QWV_OP_FIND_CONTOURS, QWV_ERR_RESOURCE_LIMIT, QWV_DIAG_CAPACITY, 0, total_points, point_capacity, 0, 0, "contour point or contour capacity is too small");
    }
    {
        uint32_t cursor = 0;
        for (uint32_t l = 1; l <= ncomp; ++l) {
            uint32_t seed = starts[l - 1];
            uint32_t sx = seed % src->width, sy = seed / src->width;
            uint32_t pc = 0;
            QwvPoint *seg = points + cursor + 1u;
            if (qwv_cancelled(&opts)) {
                qwv_zero_bytes(points, (size_t)point_capacity * sizeof(QwvPoint));
                qwv_zero_bytes(contours, (size_t)contour_capacity * sizeof(QwvContour));
                qwv_scratch_release(&opts, owned);
                return qwv_fail(diag, QWV_OP_FIND_CONTOURS, QWV_ERR_CANCELLED, QWV_DIAG_CANCELLED, 0, l, 0, 0, 0, "cancellation requested during contour tracing");
            }
            if (qwv_trace_outer(labels, src->width, src->height, l, sx, sy, seg, point_capacity - (cursor + 1u), &pc) != 0) {
                qwv_zero_bytes(points, (size_t)point_capacity * sizeof(QwvPoint));
                qwv_zero_bytes(contours, (size_t)contour_capacity * sizeof(QwvContour));
                qwv_scratch_release(&opts, owned);
                return qwv_fail(diag, QWV_OP_FIND_CONTOURS, QWV_ERR_RESOURCE_LIMIT, QWV_DIAG_CAPACITY, 0, 0, 0, 0, 0, "contour trace exceeded safety limit");
            }
            points[cursor].x = (double)sx + 0.5;
            points[cursor].y = (double)sy + 0.5;
            contours[l - 1u].label = l;
            contours[l - 1u].point_start = cursor;
            contours[l - 1u].point_count = pc + 1u;
            contours[l - 1u].hole_count = 0u;
            contours[l - 1u].is_hole = 0u;
            cursor += pc + 1u;
        }
    }
    result->contour_count = ncomp;
    result->point_count = total_points;
    result->hole_count = 0u;
    qwv_scratch_release(&opts, owned);
    qwv_succeed(diag, QWV_OP_FIND_CONTOURS, 0u);
    (void)i;
    return QWV_OK;
}

/* ----------------------------------------------------------- polygon ----- */
typedef struct QwvPair { uint32_t a, b; } QwvPair;

static double qwv_seg_dist2(QwvPoint p, QwvPoint a, QwvPoint b) {
    double dx = b.x - a.x, dy = b.y - a.y;
    double len2 = dx * dx + dy * dy;
    double t, ex, ey;
    if (len2 <= 1e-30) return (p.x - a.x) * (p.x - a.x) + (p.y - a.y) * (p.y - a.y);
    t = ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2;
    if (t < 0.0) t = 0.0; else if (t > 1.0) t = 1.0;
    ex = p.x - (a.x + t * dx); ey = p.y - (a.y + t * dy);
    return ex * ex + ey * ey;
}

QwvStatus qwv_approximate_polygon(
    const QwvPoint *points, uint32_t count, const QwvPolygonParams *params,
    QwvPoint *out, uint32_t capacity, uint32_t *out_count,
    const QwiOptions *options, QwvDiagnostic *diag) {
    QwvPolygonParams p;
    QwvOpts opts;
    QwvStatus st;
    QwvWorkspaceQuery q;
    QwvDiagnostic qd;
    size_t need = 0, i;
    void *ws, *owned = NULL;
    uint8_t *keep;
    QwvPair *stack;
    QwvPoint *work;
    uint32_t n = count;
    uint32_t outn = 0;
    uint32_t scount = 0;
    size_t wcount = count + (params == NULL || params->closed ? 1u : 0u);
    if (!qwv_diag_prepare(diag, QWV_OP_APPROXIMATE_POLYGON)) return QWV_ERR_INVALID_ARGUMENT;
    st = qwv_resolve_opts(options, &opts, diag, QWV_OP_APPROXIMATE_POLYGON);
    if (st != QWV_OK) return st;
    if (points == NULL || count == 0u || out_count == NULL) {
        return qwv_fail(diag, QWV_OP_APPROXIMATE_POLYGON, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "points/count/out_count are required");
    }
    if (params != NULL) p = *params; else qwv_polygon_params_init(&p);
    if (!isfinite(p.epsilon) || p.epsilon < 0.0) {
        return qwv_fail(diag, QWV_OP_APPROXIMATE_POLYGON, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "epsilon must be finite and >= 0");
    }
    for (i = 0; i < count; ++i) {
        if (!isfinite(points[i].x) || !isfinite(points[i].y)) {
            return qwv_fail(diag, QWV_OP_APPROXIMATE_POLYGON, QWV_ERR_NONFINITE, QWV_DIAG_NONFINITE, i, 0, 0, 0, 0, "polygon point is not finite");
        }
    }
    q.operation = QWV_OP_APPROXIMATE_POLYGON; q.width = 0u; q.height = 0u; q.point_count = count; q.params = &p;
    qwv_diagnostic_init(&qd);
    st = qwv_workspace_required(&q, &need, &qd);
    if (st != QWV_OK) return qwv_fail(diag, QWV_OP_APPROXIMATE_POLYGON, QWV_ERR_INTERNAL, QWV_DIAG_INTERNAL, 0, 0, 0, 0, 0, "workspace query failed");
    st = qwv_budget(&opts, NULL, need, diag, QWV_OP_APPROXIMATE_POLYGON);
    if (st != QWV_OK) return st;
    st = qwv_preflight_cancel(&opts, diag, QWV_OP_APPROXIMATE_POLYGON);
    if (st != QWV_OK) return st;
    ws = qwv_scratch_acquire(&opts, need, &owned, diag, QWV_OP_APPROXIMATE_POLYGON);
    if (ws == NULL) return diag != NULL ? diag->status : QWV_ERR_OUT_OF_MEMORY;
    keep = (uint8_t *)ws;
    stack = (QwvPair *)((uint8_t *)ws + qwv_align8(wcount));
    work = (QwvPoint *)((uint8_t *)stack + 2u * count * sizeof(QwvPair));
    memset(keep, 0, wcount);
    for (i = 0; i < count; ++i) work[i] = points[i];
    if (p.closed) work[count] = points[0];
    if (p.closed && count < 3u) {
        for (i = 0; i < count; ++i) { keep[i] = 1u; outn++; }
    } else {
        keep[0] = 1u;
        keep[wcount - 1u] = 1u;
        stack[0].a = 0u; stack[0].b = (uint32_t)(wcount - 1u);
        scount = 1u;
        while (scount > 0u) {
            QwvPair seg = stack[--scount];
            uint32_t best = seg.a + 1u;
            double bestd = -1.0;
            for (uint32_t k = seg.a + 1u; k < seg.b; ++k) {
                double d = qwv_seg_dist2(work[k], work[seg.a], work[seg.b]);
                if (d > bestd) { bestd = d; best = k; }
            }
            if (bestd > p.epsilon * p.epsilon) {
                keep[best] = 1u;
                stack[scount].a = seg.a; stack[scount].b = best; scount++;
                stack[scount].a = best; stack[scount].b = seg.b; scount++;
            }
            if (scount > 2u * count) break;
        }
        for (i = 0; i < wcount; ++i) if (keep[i]) outn++;
    }
    if (out == NULL) {
        {
            uint32_t w = 0;
            for (i = 0; i < wcount; ++i) if (keep[i]) {
                if (p.closed && i == count) break;
                w++;
            }
            *out_count = w;
        }
        qwv_scratch_release(&opts, owned);
        qwv_succeed(diag, QWV_OP_APPROXIMATE_POLYGON, 0u);
        return QWV_OK;
    }
    if (capacity < outn) {
        qwv_scratch_release(&opts, owned);
        return qwv_fail(diag, QWV_OP_APPROXIMATE_POLYGON, QWV_ERR_RESOURCE_LIMIT, QWV_DIAG_CAPACITY, 0, outn, capacity, 0, 0, "output capacity is too small");
    }
    {
        uint32_t w = 0;
        for (i = 0; i < wcount; ++i) if (keep[i]) {
            if (p.closed && i == count) break; /* duplicate closing point */
            out[w++] = work[i];
        }
        if (w != outn) outn = w;
    }
    *out_count = outn;
    qwv_scratch_release(&opts, owned);
    qwv_succeed(diag, QWV_OP_APPROXIMATE_POLYGON, QWV_LOSS_APPROXIMATION);
    (void)n;
    return QWV_OK;
}

static int qwv_cmp_point(const void *a, const void *b) {
    const QwvPoint *pa = (const QwvPoint *)a;
    const QwvPoint *pb = (const QwvPoint *)b;
    if (pa->x < pb->x) return -1;
    if (pa->x > pb->x) return 1;
    if (pa->y < pb->y) return -1;
    if (pa->y > pb->y) return 1;
    return 0;
}

static double qwv_cross(QwvPoint o, QwvPoint a, QwvPoint b) {
    return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
}

QwvStatus qwv_convex_hull(const QwvPoint *points, uint32_t count,
                          QwvPoint *out, uint32_t capacity,
                          uint32_t *out_count, const QwiOptions *options,
                          QwvDiagnostic *diag) {
    QwvOpts opts;
    QwvStatus st;
    QwvWorkspaceQuery q;
    QwvDiagnostic qd;
    size_t need = 0, i;
    void *ws, *owned = NULL;
    QwvPoint *copy, *hull;
    uint32_t unique = 0, k = 0, t;
    if (!qwv_diag_prepare(diag, QWV_OP_CONVEX_HULL)) return QWV_ERR_INVALID_ARGUMENT;
    st = qwv_resolve_opts(options, &opts, diag, QWV_OP_CONVEX_HULL);
    if (st != QWV_OK) return st;
    if (points == NULL || count == 0u || out_count == NULL) {
        return qwv_fail(diag, QWV_OP_CONVEX_HULL, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "points/count/out_count are required");
    }
    for (i = 0; i < count; ++i) {
        if (!isfinite(points[i].x) || !isfinite(points[i].y)) {
            return qwv_fail(diag, QWV_OP_CONVEX_HULL, QWV_ERR_NONFINITE, QWV_DIAG_NONFINITE, i, 0, 0, 0, 0, "hull point is not finite");
        }
    }
    q.operation = QWV_OP_CONVEX_HULL; q.width = 0u; q.height = 0u; q.point_count = count; q.params = NULL;
    qwv_diagnostic_init(&qd);
    st = qwv_workspace_required(&q, &need, &qd);
    if (st != QWV_OK) return qwv_fail(diag, QWV_OP_CONVEX_HULL, QWV_ERR_INTERNAL, QWV_DIAG_INTERNAL, 0, 0, 0, 0, 0, "workspace query failed");
    st = qwv_budget(&opts, NULL, need, diag, QWV_OP_CONVEX_HULL);
    if (st != QWV_OK) return st;
    st = qwv_preflight_cancel(&opts, diag, QWV_OP_CONVEX_HULL);
    if (st != QWV_OK) return st;
    ws = qwv_scratch_acquire(&opts, need, &owned, diag, QWV_OP_CONVEX_HULL);
    if (ws == NULL) return diag != NULL ? diag->status : QWV_ERR_OUT_OF_MEMORY;
    copy = (QwvPoint *)ws;
    hull = copy + count;
    memcpy(copy, points, (size_t)count * sizeof(QwvPoint));
    qsort(copy, count, sizeof(QwvPoint), qwv_cmp_point);
    for (i = 0; i < count; ++i) {
        if (unique == 0u || copy[i].x != copy[unique - 1u].x || copy[i].y != copy[unique - 1u].y) {
            copy[unique++] = copy[i];
        }
    }
    if (unique == 1u) {
        k = 1u; hull[0] = copy[0];
    } else {
        for (i = 0; i < unique; ++i) {
            while (k >= 2u && qwv_cross(hull[k - 2u], hull[k - 1u], copy[i]) <= 0.0) k--;
            hull[k++] = copy[i];
        }
        t = k + 1u;
        for (i = unique - 1u; i > 0u; --i) {
            while (k >= t && qwv_cross(hull[k - 2u], hull[k - 1u], copy[i - 1u]) <= 0.0) k--;
            hull[k++] = copy[i - 1u];
        }
        k--;
    }
    if (out == NULL) {
        *out_count = k;
        qwv_scratch_release(&opts, owned);
        qwv_succeed(diag, QWV_OP_CONVEX_HULL, 0u);
        return QWV_OK;
    }
    if (capacity < k) {
        qwv_scratch_release(&opts, owned);
        return qwv_fail(diag, QWV_OP_CONVEX_HULL, QWV_ERR_RESOURCE_LIMIT, QWV_DIAG_CAPACITY, 0, k, capacity, 0, 0, "hull output capacity is too small");
    }
    memcpy(out, hull, (size_t)k * sizeof(QwvPoint));
    *out_count = k;
    qwv_scratch_release(&opts, owned);
    qwv_succeed(diag, QWV_OP_CONVEX_HULL, 0u);
    return QWV_OK;
}

QwvStatus qwv_bounding_rect(const QwvPoint *points, uint32_t count,
                            QwvRect *out, const QwiOptions *options,
                            QwvDiagnostic *diag) {
    QwvOpts opts;
    QwvStatus st;
    double minx, miny, maxx, maxy;
    uint32_t i;
    if (!qwv_diag_prepare(diag, QWV_OP_BOUNDING_RECT)) return QWV_ERR_INVALID_ARGUMENT;
    st = qwv_resolve_opts(options, &opts, diag, QWV_OP_BOUNDING_RECT);
    if (st != QWV_OK) return st;
    if (points == NULL || count == 0u || out == NULL) {
        return qwv_fail(diag, QWV_OP_BOUNDING_RECT, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "points/count/out are required");
    }
    minx = maxx = points[0].x; miny = maxy = points[0].y;
    for (i = 0; i < count; ++i) {
        if (!isfinite(points[i].x) || !isfinite(points[i].y)) {
            return qwv_fail(diag, QWV_OP_BOUNDING_RECT, QWV_ERR_NONFINITE, QWV_DIAG_NONFINITE, i, 0, 0, 0, 0, "bounding point is not finite");
        }
        if (points[i].x < minx) minx = points[i].x;
        if (points[i].x > maxx) maxx = points[i].x;
        if (points[i].y < miny) miny = points[i].y;
        if (points[i].y > maxy) maxy = points[i].y;
    }
    st = qwv_preflight_cancel(&opts, diag, QWV_OP_BOUNDING_RECT);
    if (st != QWV_OK) return st;
    out->x = minx; out->y = miny; out->width = maxx - minx; out->height = maxy - miny;
    qwv_succeed(diag, QWV_OP_BOUNDING_RECT, 0u);
    return QWV_OK;
}

/* ------------------------------------------------------------- lines ----- */
QwvStatus qwv_detect_lines(const QwiView *src, const QwvLineParams *params,
                           QwvLine *lines, uint32_t line_capacity,
                           QwvLinesResult *result, const QwiOptions *options,
                           QwvDiagnostic *diag) {
    QwvLineParams p;
    QwvOpts opts;
    QwvStatus st;
    QwvWorkspaceQuery q;
    QwvDiagnostic qd;
    size_t need = 0;
    void *ws, *owned = NULL;
    uint32_t *acc;
    uint32_t theta_count, rho_count;
    double dmax, rho_step;
    size_t fg = 0;
    uint32_t x, y, ti;
    uint32_t outn = 0;
    if (!qwv_diag_prepare(diag, QWV_OP_DETECT_LINES)) return QWV_ERR_INVALID_ARGUMENT;
    st = qwv_resolve_opts(options, &opts, diag, QWV_OP_DETECT_LINES);
    if (st != QWV_OK) return st;
    st = qwv_validate_src(src, diag, QWV_OP_DETECT_LINES);
    if (st != QWV_OK) return st;
    if (result == NULL) return qwv_fail(diag, QWV_OP_DETECT_LINES, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "lines result is required");
    if (params != NULL) p = *params; else qwv_line_params_init(&p);
    if (!(p.theta_step_degrees >= 0.25) || p.theta_step_degrees > 10.0 || !(p.rho_step > 0.0) ||
        p.rho_step > 100.0 || p.max_lines == 0u || p.max_lines > 64u) {
        return qwv_fail(diag, QWV_OP_DETECT_LINES, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "line Hough parameters are invalid");
    }
    if (lines != NULL && line_capacity < p.max_lines) {
        return qwv_fail(diag, QWV_OP_DETECT_LINES, QWV_ERR_RESOURCE_LIMIT, QWV_DIAG_CAPACITY, 0, p.max_lines, line_capacity, 0, 0, "line output capacity is too small");
    }
    dmax = hypot((double)src->width, (double)src->height);
    rho_step = p.rho_step;
    theta_count = (uint32_t)ceil(180.0 / p.theta_step_degrees);
    rho_count = (uint32_t)ceil(2.0 * dmax / rho_step) + 2u;
    if ((uint64_t)theta_count * rho_count > 1000000000u) {
        return qwv_fail(diag, QWV_OP_DETECT_LINES, QWV_ERR_RESOURCE_LIMIT, QWV_DIAG_BUDGET, 0, 0, 0, 0, 0, "Hough accumulator is too large");
    }
    q.operation = QWV_OP_DETECT_LINES; q.width = src->width; q.height = src->height; q.point_count = 0u; q.params = &p;
    qwv_diagnostic_init(&qd);
    st = qwv_workspace_required(&q, &need, &qd);
    if (st != QWV_OK) return qwv_fail(diag, QWV_OP_DETECT_LINES, QWV_ERR_INTERNAL, QWV_DIAG_INTERNAL, 0, 0, 0, 0, 0, "workspace query failed");
    st = qwv_budget(&opts, src, need, diag, QWV_OP_DETECT_LINES);
    if (st != QWV_OK) return st;
    st = qwv_preflight_cancel(&opts, diag, QWV_OP_DETECT_LINES);
    if (st != QWV_OK) return st;
    ws = qwv_scratch_acquire(&opts, need, &owned, diag, QWV_OP_DETECT_LINES);
    if (ws == NULL) return diag != NULL ? diag->status : QWV_ERR_OUT_OF_MEMORY;
    acc = (uint32_t *)ws;
    memset(acc, 0, (size_t)theta_count * rho_count * sizeof(uint32_t));
    for (y = 0; y < src->height; ++y) {
        const uint8_t *row = (const uint8_t *)src->data + (size_t)y * src->stride;
        if (qwv_cancelled(&opts)) {
            qwv_scratch_release(&opts, owned);
            return qwv_fail(diag, QWV_OP_DETECT_LINES, QWV_ERR_CANCELLED, QWV_DIAG_CANCELLED, 0, y, 0, 0, 0, "cancellation requested during Hough voting");
        }
        for (x = 0; x < src->width; ++x) {
            if (row[x] == 0u) continue;
            fg++;
            for (ti = 0; ti < theta_count; ++ti) {
                double theta = (double)ti * p.theta_step_degrees * (3.14159265358979323846 / 180.0);
                double rho = ((double)x + 0.5) * cos(theta) + ((double)y + 0.5) * sin(theta);
                long bin = (long)floor((rho + dmax) / rho_step);
                if (bin < 0) bin = 0;
                if ((uint32_t)bin >= rho_count) bin = (long)rho_count - 1;
                acc[(size_t)ti * rho_count + (uint32_t)bin]++;
            }
        }
    }
    /* Greedy peak extraction with 5x5 suppression. */
    while (outn < p.max_lines) {
        uint32_t best = 0;
        uint32_t best_ti = 0, best_ri = 0;
        uint32_t ti2, ri2;
        for (ti = 0; ti < theta_count; ++ti) {
            for (ri2 = 0; ri2 < rho_count; ++ri2) {
                uint32_t v = acc[(size_t)ti * rho_count + ri2];
                if (v > best) { best = v; best_ti = ti; best_ri = ri2; }
            }
        }
        if (best < p.min_votes) break;
        {
            double theta = (double)best_ti * p.theta_step_degrees * (3.14159265358979323846 / 180.0);
            double rho = -dmax + ((double)best_ri + 0.5) * rho_step;
            if (lines != NULL) {
                lines[outn].rho = rho;
                lines[outn].theta_radians = theta;
                lines[outn].point_x = rho * cos(theta);
                lines[outn].point_y = rho * sin(theta);
                lines[outn].direction_x = -sin(theta);
                lines[outn].direction_y = cos(theta);
                lines[outn].votes = best;
            }
        }
        outn++;
        for (ti2 = best_ti > 2u ? best_ti - 2u : 0u;
             ti2 <= best_ti + 2u && ti2 < theta_count; ++ti2) {
            for (ri2 = best_ri > 2u ? best_ri - 2u : 0u;
                 ri2 <= best_ri + 2u && ri2 < rho_count; ++ri2) {
                acc[(size_t)ti2 * rho_count + ri2] = 0;
            }
        }
    }
    result->line_count = outn;
    result->foreground_pixels = (uint32_t)fg;
    qwv_scratch_release(&opts, owned);
    qwv_succeed(diag, QWV_OP_DETECT_LINES, QWV_LOSS_QUANTIZATION);
    return QWV_OK;
}

/* -------------------------------------------------------- homography ----- */
static int qwv_solve_h4(const QwvPoint dst[4], const QwvPoint src[4], double h[9]) {
    double m[8][9];
    int i, j, k;
    memset(m, 0, sizeof(m));
    for (i = 0; i < 4; ++i) {
        double x = dst[i].x, y = dst[i].y;
        double u = src[i].x, v = src[i].y;
        int r = i * 2;
        m[r][0] = x; m[r][1] = y; m[r][2] = 1.0;
        m[r][6] = -u * x; m[r][7] = -u * y; m[r][8] = u;
        m[r + 1][3] = x; m[r + 1][4] = y; m[r + 1][5] = 1.0;
        m[r + 1][6] = -v * x; m[r + 1][7] = -v * y; m[r + 1][8] = v;
    }
    for (i = 0; i < 8; ++i) {
        int pivot = i;
        double mag = fabs(m[i][i]);
        for (j = i + 1; j < 8; ++j) {
            if (fabs(m[j][i]) > mag) { mag = fabs(m[j][i]); pivot = j; }
        }
        if (mag < 1e-10) return 0;
        if (pivot != i) {
            for (k = i; k < 9; ++k) {
                double tmp = m[i][k]; m[i][k] = m[pivot][k]; m[pivot][k] = tmp;
            }
        }
        {
            double div = m[i][i];
            for (k = i; k < 9; ++k) m[i][k] /= div;
        }
        for (j = 0; j < 8; ++j) {
            double f;
            if (j == i) continue;
            f = m[j][i];
            for (k = i; k < 9; ++k) m[j][k] -= f * m[i][k];
        }
    }
    for (i = 0; i < 8; ++i) {
        if (!isfinite(m[i][8])) return 0;
        h[i] = m[i][8];
    }
    h[8] = 1.0;
    return 1;
}

QwvStatus qwv_homography_solve(const QwvPoint dst[4], const QwvPoint src[4],
                               double out[9], const QwiOptions *options,
                               QwvDiagnostic *diag) {
    QwvOpts opts;
    QwvStatus st;
    int i;
    if (!qwv_diag_prepare(diag, QWV_OP_HOMOGRAPHY_SOLVE)) return QWV_ERR_INVALID_ARGUMENT;
    st = qwv_resolve_opts(options, &opts, diag, QWV_OP_HOMOGRAPHY_SOLVE);
    if (st != QWV_OK) return st;
    if (dst == NULL || src == NULL || out == NULL) {
        return qwv_fail(diag, QWV_OP_HOMOGRAPHY_SOLVE, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "dst/src/out are required");
    }
    for (i = 0; i < 4; ++i) {
        if (!isfinite(dst[i].x) || !isfinite(dst[i].y) || !isfinite(src[i].x) || !isfinite(src[i].y)) {
            return qwv_fail(diag, QWV_OP_HOMOGRAPHY_SOLVE, QWV_ERR_NONFINITE, QWV_DIAG_NONFINITE, i, 0, 0, 0, 0, "homography point is not finite");
        }
    }
    st = qwv_preflight_cancel(&opts, diag, QWV_OP_HOMOGRAPHY_SOLVE);
    if (st != QWV_OK) return st;
    if (!qwv_solve_h4(dst, src, out)) {
        return qwv_fail(diag, QWV_OP_HOMOGRAPHY_SOLVE, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "homography system is singular or degenerate");
    }
    qwv_succeed(diag, QWV_OP_HOMOGRAPHY_SOLVE, 0u);
    return QWV_OK;
}

QwvStatus qwv_quad_homography(const QwvQuadResult *quad, double out[9],
                              const QwiOptions *options, QwvDiagnostic *diag) {
    QwvPoint dst[4];
    if (quad == NULL || out == NULL || quad->rect_width == 0u || quad->rect_height == 0u) {
        return qwv_fail(diag, QWV_OP_HOMOGRAPHY_SOLVE, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "quad geometry/out are invalid");
    }
    dst[0].x = 0.0; dst[0].y = 0.0;
    dst[1].x = (double)quad->rect_width; dst[1].y = 0.0;
    dst[2].x = (double)quad->rect_width; dst[2].y = (double)quad->rect_height;
    dst[3].x = 0.0; dst[3].y = (double)quad->rect_height;
    return qwv_homography_solve(dst, quad->corners, out, options, diag);
}

/* ------------------------------------------------------------- quads ----- */
typedef struct QwvFitLine {
    double slope;
    double offset;
    double rms;
    uint32_t points;
    int valid;
} QwvFitLine;

static void qwv_fit_once(const QwvPoint *pts, const uint8_t *active,
                         uint32_t n, int horizontal, QwvFitLine *line) {
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    uint32_t used = 0, i;
    line->valid = 0; line->points = 0; line->rms = 0.0; line->slope = 0.0; line->offset = 0.0;
    for (i = 0; i < n; ++i) {
        double x, y;
        if (!active[i]) continue;
        x = horizontal ? pts[i].x : pts[i].y;
        y = horizontal ? pts[i].y : pts[i].x;
        sx += x; sy += y; sxx += x * x; sxy += x * y; used++;
    }
    line->points = used;
    if (used < 4u) return;
    {
        double den = (double)used * sxx - sx * sx;
        if (fabs(den) < 1e-9) return;
        line->slope = ((double)used * sxy - sx * sy) / den;
        line->offset = (sy - line->slope * sx) / (double)used;
        line->rms = 0.0;
        for (i = 0; i < n; ++i) {
            double x, y, err;
            if (!active[i]) continue;
            x = horizontal ? pts[i].x : pts[i].y;
            y = horizontal ? pts[i].y : pts[i].x;
            err = y - (line->slope * x + line->offset);
            line->rms += err * err;
        }
        line->rms = sqrt(line->rms / (double)used);
        line->valid = 1;
    }
}

static int qwv_cmp_dbl(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static void qwv_fit_segment(const QwvPoint *pts, uint32_t n, int horizontal,
                            uint8_t *active, double *resid, uint32_t maxn,
                            QwvFitLine *line) {
    int iter;
    uint32_t i;
    memset(line, 0, sizeof(*line));
    if (n < 6u || n > maxn) return;
    memset(active, 1, n);
    for (iter = 0; iter < 4; ++iter) {
        uint32_t used = 0;
        double threshold;
        qwv_fit_once(pts, active, n, horizontal, line);
        if (!line->valid) return;
        for (i = 0; i < n; ++i) {
            double x, y;
            if (!active[i]) continue;
            x = horizontal ? pts[i].x : pts[i].y;
            y = horizontal ? pts[i].y : pts[i].x;
            resid[used++] = fabs(y - (line->slope * x + line->offset));
        }
        if (used < 6u) break;
        qsort(resid, used, sizeof(double), qwv_cmp_dbl);
        threshold = resid[(used * 85u) / 100u];
        if (threshold < 1.0) threshold = 1.0;
        for (i = 0; i < n; ++i) {
            double x, y;
            if (!active[i]) continue;
            x = horizontal ? pts[i].x : pts[i].y;
            y = horizontal ? pts[i].y : pts[i].x;
            if (fabs(y - (line->slope * x + line->offset)) > threshold) active[i] = 0u;
        }
    }
    qwv_fit_once(pts, active, n, horizontal, line);
}

static void qwv_pick_line(const QwvPoint *pts, uint32_t n, int horizontal,
                          uint8_t *active, double *resid, uint32_t maxn,
                          QwvFitLine *out) {
    uint32_t half = n / 2u;
    QwvFitLine a, b;
    qwv_fit_segment(pts, half, horizontal, active, resid, maxn, &a);
    qwv_fit_segment(pts + half, n - half, horizontal, active, resid, maxn, &b);
    if (!a.valid) *out = b;
    else if (!b.valid) *out = a;
    else *out = (a.rms <= b.rms) ? a : b;
}

QwvStatus qwv_quad_from_mask(const QwiView *mask, const QwvQuadParams *params,
                             int invert, QwvQuadResult *result,
                             const QwvOpts *opts, void *quad_ws,
                             size_t quad_ws_bytes, QwvDiagnostic *diag) {
    QwvQuadParams p;
    uint32_t W = mask->width, H = mask->height;
    size_t M = W > H ? W : H;
    size_t need_points = (size_t)16u * (2u * W + 2u * H);
    size_t need = need_points + 16u * M + 4096u;
    QwvPoint *top, *bottom, *left, *right;
    double *resid;
    uint8_t *active;
    uint32_t ntop = 0, nbottom = 0, nleft = 0, nright = 0;
    uint32_t x, y;
    QwvFitLine lt, lb, ll, lr;
    double maxrms, area;
    double c[4][2];
    int i;
    if (quad_ws == NULL || quad_ws_bytes < need) {
        return qwv_fail(diag, QWV_OP_FIND_QUAD, QWV_ERR_WORKSPACE, QWV_DIAG_WORKSPACE, 0, 0, 0, need, 0, "quad workspace is too small");
    }
    memset(result, 0, sizeof(*result));
    (void)opts;
    result->state = QWV_DETECTION_NONE;
    if (params != NULL) p = *params; else qwv_quad_params_init(&p);
    top = (QwvPoint *)quad_ws;
    bottom = top + W;
    left = bottom + W;
    right = left + H;
    resid = (double *)((uint8_t *)quad_ws + need_points);
    active = (uint8_t *)(resid + M);
    for (x = 0; x < W; ++x) {
        uint32_t first = H, last = 0;
        int any = 0;
        for (y = 0; y < H; ++y) {
            const uint8_t *row = (const uint8_t *)mask->data + (size_t)y * mask->stride;
            if (qwv_is_foreground(row[x], invert)) { if (!any) { first = y; any = 1; } last = y; }
        }
        if (any) {
            top[ntop].x = (double)x + 0.5; top[ntop].y = (double)first + 0.5; ntop++;
            bottom[nbottom].x = (double)x + 0.5; bottom[nbottom].y = (double)last + 0.5; nbottom++;
        }
    }
    for (y = 0; y < H; ++y) {
        const uint8_t *row = (const uint8_t *)mask->data + (size_t)y * mask->stride;
        uint32_t first = W, last = 0;
        int any = 0;
        for (x = 0; x < W; ++x) {
            if (qwv_is_foreground(row[x], invert)) { if (!any) { first = x; any = 1; } last = x; }
        }
        if (any) {
            left[nleft].x = (double)first + 0.5; left[nleft].y = (double)y + 0.5; nleft++;
            right[nright].x = (double)last + 0.5; right[nright].y = (double)y + 0.5; nright++;
        }
    }
    if (ntop < p.min_side_points || nbottom < p.min_side_points ||
        nleft < p.min_side_points || nright < p.min_side_points) return QWV_OK;
    qwv_pick_line(top, ntop, 1, active, resid, (uint32_t)M, &lt);
    qwv_pick_line(bottom, nbottom, 1, active, resid, (uint32_t)M, &lb);
    qwv_pick_line(left, nleft, 0, active, resid, (uint32_t)M, &ll);
    qwv_pick_line(right, nright, 0, active, resid, (uint32_t)M, &lr);
    if (!lt.valid || !lb.valid || !ll.valid || !lr.valid) return QWV_OK;
    maxrms = fmax(fmax(lt.rms, lb.rms), fmax(ll.rms, lr.rms));
    if (maxrms > p.max_line_rms_fraction * (double)M) return QWV_OK;
    /* Intersections: TL, TR, BR, BL. */
    {
        double den;
        den = 1.0 - lt.slope * ll.slope;
        if (fabs(den) < 1e-8) return QWV_OK;
        c[0][0] = (ll.slope * lt.offset + ll.offset) / den; c[0][1] = lt.slope * c[0][0] + lt.offset;
        den = 1.0 - lt.slope * lr.slope;
        if (fabs(den) < 1e-8) return QWV_OK;
        c[1][0] = (lr.slope * lt.offset + lr.offset) / den; c[1][1] = lt.slope * c[1][0] + lt.offset;
        den = 1.0 - lb.slope * lr.slope;
        if (fabs(den) < 1e-8) return QWV_OK;
        c[2][0] = (lr.slope * lb.offset + lr.offset) / den; c[2][1] = lb.slope * c[2][0] + lb.offset;
        den = 1.0 - lb.slope * ll.slope;
        if (fabs(den) < 1e-8) return QWV_OK;
        c[3][0] = (ll.slope * lb.offset + ll.offset) / den; c[3][1] = lb.slope * c[3][0] + lb.offset;
    }
    for (i = 0; i < 4; ++i) {
        if (!isfinite(c[i][0]) || !isfinite(c[i][1])) return QWV_OK;
        if (c[i][0] < -2.0 || c[i][1] < -2.0 ||
            c[i][0] > (double)W + 2.0 || c[i][1] > (double)H + 2.0) return QWV_OK;
        if (c[i][0] < 0.0) c[i][0] = 0.0;
        if (c[i][1] < 0.0) c[i][1] = 0.0;
        if (c[i][0] > (double)W) c[i][0] = (double)W;
        if (c[i][1] > (double)H) c[i][1] = (double)H;
    }
    area = 0.0;
    for (i = 0; i < 4; ++i) {
        int j = (i + 1) & 3;
        area += c[i][0] * c[j][1] - c[j][0] * c[i][1];
    }
    area = fabs(area) * 0.5;
    {
        double area_fraction = area / ((double)W * (double)H);
        double rms_norm = maxrms / (double)M;
        double line_q = 1.0 - fmin(1.0, rms_norm / fmax(p.max_line_rms_fraction, 1e-9));
        double area_q = fmin(1.0, area_fraction / fmax(p.min_area_fraction, 1e-9));
        double conf = 0.7 * line_q + 0.3 * area_q;
        int frame_like = 1;
        double frame[4][2] = {{0,0},{(double)W,0},{(double)W,(double)H},{0,(double)H}};
        for (i = 0; i < 4; ++i) {
            if (fabs(c[i][0] - frame[i][0]) > 3.0 || fabs(c[i][1] - frame[i][1]) > 3.0) frame_like = 0;
        }
        if (area_fraction > 0.97 && frame_like) conf *= 0.25;
        if (area_fraction < p.min_area_fraction * 0.5) {
            result->state = QWV_DETECTION_NONE;
            return QWV_OK;
        }
        result->state = (conf >= p.min_confidence && !(frame_like && area_fraction > 0.97))
                            ? QWV_DETECTION_FOUND : QWV_DETECTION_LOW_CONFIDENCE;
        result->confidence = conf;
        result->line_rms = maxrms;
        result->area_fraction = area_fraction;
        for (i = 0; i < 4; ++i) { result->corners[i].x = c[i][0]; result->corners[i].y = c[i][1]; }
        {
            double tw = hypot(c[1][0] - c[0][0], c[1][1] - c[0][1]);
            double bw = hypot(c[2][0] - c[3][0], c[2][1] - c[3][1]);
            double lh = hypot(c[3][0] - c[0][0], c[3][1] - c[0][1]);
            double rh = hypot(c[2][0] - c[1][0], c[2][1] - c[1][1]);
            double ow = (tw + bw) * 0.5, oh = (lh + rh) * 0.5;
            if (!(ow >= 1.0 && oh >= 1.0)) { result->state = QWV_DETECTION_NONE; return QWV_OK; }
            result->rect_width = (uint32_t)floor(ow + 0.5);
            result->rect_height = (uint32_t)floor(oh + 0.5);
            if (result->rect_width == 0u) result->rect_width = 1u;
            if (result->rect_height == 0u) result->rect_height = 1u;
        }
        {
            QwvPoint dst4[4];
            dst4[0].x = 0.0; dst4[0].y = 0.0;
            dst4[1].x = (double)result->rect_width; dst4[1].y = 0.0;
            dst4[2].x = (double)result->rect_width; dst4[2].y = (double)result->rect_height;
            dst4[3].x = 0.0; dst4[3].y = (double)result->rect_height;
            if (!qwv_solve_h4(dst4, result->corners, result->homography)) {
                result->state = QWV_DETECTION_NONE;
                return QWV_OK;
            }
        }
    }
    return QWV_OK;
}

QwvStatus qwv_find_quad(const QwiView *mask, const QwvQuadParams *params,
                        QwvQuadResult *result, const QwiOptions *options,
                        QwvDiagnostic *diag) {
    QwvOpts opts;
    QwvStatus st;
    QwvWorkspaceQuery q;
    QwvDiagnostic qd;
    size_t need = 0;
    void *ws, *owned = NULL;
    QwvQuadParams p;
    if (!qwv_diag_prepare(diag, QWV_OP_FIND_QUAD)) return QWV_ERR_INVALID_ARGUMENT;
    st = qwv_resolve_opts(options, &opts, diag, QWV_OP_FIND_QUAD);
    if (st != QWV_OK) return st;
    st = qwv_validate_src(mask, diag, QWV_OP_FIND_QUAD);
    if (st != QWV_OK) return st;
    if (result == NULL) return qwv_fail(diag, QWV_OP_FIND_QUAD, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "quad result is required");
    if (params != NULL) p = *params; else qwv_quad_params_init(&p);
    q.operation = QWV_OP_FIND_QUAD; q.width = mask->width; q.height = mask->height; q.point_count = 0u; q.params = &p;
    qwv_diagnostic_init(&qd);
    st = qwv_workspace_required(&q, &need, &qd);
    if (st != QWV_OK) return qwv_fail(diag, QWV_OP_FIND_QUAD, QWV_ERR_INTERNAL, QWV_DIAG_INTERNAL, 0, 0, 0, 0, 0, "workspace query failed");
    st = qwv_budget(&opts, mask, need, diag, QWV_OP_FIND_QUAD);
    if (st != QWV_OK) return st;
    st = qwv_preflight_cancel(&opts, diag, QWV_OP_FIND_QUAD);
    if (st != QWV_OK) return st;
    ws = qwv_scratch_acquire(&opts, need, &owned, diag, QWV_OP_FIND_QUAD);
    if (ws == NULL) return diag != NULL ? diag->status : QWV_ERR_OUT_OF_MEMORY;
    st = qwv_quad_from_mask(mask, &p, 0, result, &opts, ws, need, diag);
    qwv_scratch_release(&opts, owned);
    if (st == QWV_OK) qwv_succeed(diag, QWV_OP_FIND_QUAD, 0u);
    return st;
}
