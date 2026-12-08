/* SPDX-License-Identifier: GPL-2.0-only */
#include <cairo/cairo.h>
#include <pango/pangocairo.h>
#include <stdio.h>
#include <wayland-util.h>
#include <wayland-client.h>

#include "render.h"
#include "buffer.h"
#include "state.h"
#include "shm.h"
#include "util.h"
#include "wayland.h"

#include "wlr-foreign-toplevel-management-unstable-v1-client-protocol.h"

static void
reset_layout(PangoLayout *layout)
{
	pango_layout_set_width(layout, -1);
	pango_layout_set_height(layout, 0);
	pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_NONE);
	pango_layout_set_single_paragraph_mode(layout, FALSE);
}

static void
draw_text_box(struct buffer_context *buf_ctx, struct face *face, int x, int width, int height,
		int text_height)
{
	cairo_set_source_rgb(buf_ctx->cairo_ctx, BG(*face));
	cairo_rectangle(buf_ctx->cairo_ctx, x, 0, width, height);
	cairo_fill(buf_ctx->cairo_ctx);

	cairo_set_source_rgb(buf_ctx->cairo_ctx, FG(*face));
	cairo_move_to(buf_ctx->cairo_ctx, x + PADDING, (height - text_height) / 2.0);
	pango_cairo_show_layout(buf_ctx->cairo_ctx, buf_ctx->pango_layout);
}

static int
draw_workspaces(struct buffer_context *buf_ctx, struct labline_state *state)
{
	if (wl_list_empty(&state->workspaces)) {
		return 0;
	}

	reset_layout(buf_ctx->pango_layout);

	pango_layout_set_width(buf_ctx->pango_layout, -1);

	int text_width, text_height;
	int x_offset = 0;

	struct workspace *ws;
	wl_list_for_each_reverse(ws, &state->workspaces, node) {
		struct face *face;
		if (ws->state == 1) {
			face = &state->faces.primary;
		} else {
			face = &state->faces.secondary;
		}

		pango_layout_set_attributes(buf_ctx->pango_layout, NULL);

		pango_layout_set_text(buf_ctx->pango_layout, ws->name, -1);
		pango_layout_get_pixel_size(buf_ctx->pango_layout, &text_width, &text_height);

		int box_width = text_width + 2*PADDING;
		draw_text_box(buf_ctx, face, x_offset, box_width, state->height, text_height);

		x_offset += box_width;
	}

	return x_offset;
}

static int
draw_status(struct buffer_context *buf_ctx, struct labline_state *state,
		int workspaces_offset)
{
	if (!state->statusline || state->statusline[0] == '\0') {
		return state->width;
	}

	reset_layout(buf_ctx->pango_layout);

	int wrap_width = MIN(state->width - workspaces_offset, state->width * 0.75) - 2*PADDING;

	if (wrap_width < state->width * 0.1) {
		warn("No space left for the statusline");
		return state->width;
	}

	pango_layout_set_width(buf_ctx->pango_layout, wrap_width * PANGO_SCALE);
	pango_layout_set_ellipsize(buf_ctx->pango_layout, PANGO_ELLIPSIZE_START);
	pango_layout_set_wrap(buf_ctx->pango_layout, PANGO_WRAP_WORD_CHAR);
	pango_layout_set_text(buf_ctx->pango_layout, state->statusline, -1);

	int text_width, text_height;
	pango_layout_get_pixel_size(buf_ctx->pango_layout, &text_width, &text_height);

	int box_width = text_width + 2*PADDING;
	int x_offset  = state->width - box_width;

	struct face *face = &state->faces.secondary;

	draw_text_box(buf_ctx, face, x_offset, box_width, state->height, text_height);

	return x_offset;
}

static void
draw_window(struct buffer_context *buf_ctx, struct labline_state *state,
		int workspaces_offset, int status_offset)
{
	reset_layout(buf_ctx->pango_layout);

	struct toplevel *toplevel = state->active_toplevel;

	if (!toplevel) {
		/* Fill the rest of the panel */
		cairo_set_source_rgb(buf_ctx->cairo_ctx, BG(state->faces.secondary));
		cairo_rectangle(buf_ctx->cairo_ctx, workspaces_offset, 0,
			status_offset - workspaces_offset, state->height);
		cairo_fill(buf_ctx->cairo_ctx);
		return;
	}

	if (workspaces_offset + 2*PADDING >= status_offset) {
		warn("Overlap: workspaces_offset = %d, status_offset = %d", workspaces_offset,
			status_offset);
		return;
	}

	int box_width = status_offset - workspaces_offset;

	pango_layout_set_width(buf_ctx->pango_layout, (box_width - 2 * PADDING) * PANGO_SCALE);
	pango_layout_set_ellipsize(buf_ctx->pango_layout, PANGO_ELLIPSIZE_END);
	pango_layout_set_wrap(buf_ctx->pango_layout, PANGO_WRAP_WORD_CHAR);
	pango_layout_set_text(buf_ctx->pango_layout, toplevel->title, -1);

	int text_width, text_height;
	pango_layout_get_pixel_size(buf_ctx->pango_layout, &text_width, &text_height);

	struct face *face = &state->faces.primary;

	draw_text_box(buf_ctx, face, workspaces_offset, box_width, state->height, text_height);
}

static void
draw_panel(struct buffer_context *buf_ctx, struct labline_state *state)
{
	int workspaces_offset = draw_workspaces(buf_ctx, state);
	int status_offset = draw_status(buf_ctx, state, workspaces_offset);
	draw_window(buf_ctx, state, workspaces_offset, status_offset);

	cairo_surface_flush(buf_ctx->cairo_surface);
}

void
render(struct labline_state *state)
{
	if (state->width == 0) {
		/* The surface is not initialized */
		return;
	}

	struct buffer_context *buf_ctx = state->buffer;

	if (!buf_ctx->busy) {
		if (buf_ctx->stale) {
			buffer_realloc(buf_ctx, state);
			wayland_buffer_add_listener(buf_ctx);
		}

		draw_panel(buf_ctx, state);
		wl_surface_attach(state->surface, buf_ctx->wl_buffer, 0, 0);
		wl_surface_damage_buffer(state->surface, 0, 0, state->width, state->height);
		wl_surface_commit(state->surface);
		buf_ctx->busy = true;
	}
}
