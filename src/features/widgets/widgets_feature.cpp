#include "widgets_internal.h"
#include "widgets_layout.h"
#include "widgets_chrome.h"
#include "widgets_timers.h"
#include "reach/core/typography.h"
#include "reach/features/common/pressable.h"
#include "reach/features/common/draggable.h"
#include "reach/features/common/now_playing_artwork.h"
#include "reach/features/common/ui_controls.h"

#include <algorithm>
#include <iterator>
#include <cstring>
#include <cmath>
#include <new>
#include <vector>
#include "reach/core/metrics.h"
#include "reach/core/motion_presets.h"

struct reach_widget_snap
{
    reach_motion x;
    reach_motion y;
};

struct reach_widgets
{
    reach_widgets_routes routes;
    reach_widget_placement_writer placement_writer;
    reach_widget_placement_intent pending_placement;
    reach_rect_f32 previous_placement_bounds;
    bool placement_pending;
    reach_system_stats *stats;
    reach_now_playing_service *now_playing;
    reach_clock *clock;
    reach_icon_service *icons;
    reach_clock_snapshot clock_snapshot;
    reach_system_stats_snapshot stats_snapshot;
    reach_now_playing_snapshot media_snapshot;
    reach_rect_f32 desktop_bounds;
    reach_rect_f32 placement_bounds;
    reach_rect_f32 cards[REACH_MAX_DESKTOP_WIDGETS];
    reach_widget_snap snaps[REACH_MAX_DESKTOP_WIDGETS];
    reach_config_widget_placement placements[REACH_MAX_DESKTOP_WIDGETS];
    float dpi_scale;
    int32_t drag_index;
    int32_t hovered_index;
    int32_t resizing;
    int32_t calendar_month_offset;
    reach_draggable drag_gesture;
    reach_rect_f32 drag_origin;
    reach_rect_f32 drag_restore;
    reach_rect_f32 drag_destination;
    std::vector<reach_rect_f32> drag_occupied;
    double drag_preview_deadline;
    bool drag_has_destination;
    bool drag_preview_ready;
    bool drag_interrupted;
    bool layout_dirty;
    uint32_t enabled_mask;
    uint32_t glass_mask;
    bool free_size;
    bool desktop_hidden;
    reach_motion presence;
    reach_pressable control_pressable;
    double stopwatch_elapsed;
    double stopwatch_started;
    double stopwatch_deadline;
    int32_t stopwatch_running;
    reach_pomodoro pomodoro;
    double productivity_deadline;
    bool pomodoro_completed;
    double analog_hand_epoch_seconds;
    double analog_hand_clock_seconds;
    double analog_hand_deadline;
};

static void reach_widgets_publish_cards(const reach_widgets *widgets)
{
    if (widgets->routes.cards_changed == nullptr)
    {
        return;
    }
    reach_rect_f32 cards[REACH_MAX_DESKTOP_WIDGETS];
    size_t count = 0;
    for (size_t index = 0; index < REACH_MAX_DESKTOP_WIDGETS; ++index)
    {
        const auto &card = widgets->cards[index];
        if ((widgets->enabled_mask & (1u << index)) && card.width > 0.0f && card.height > 0.0f)
        {
            cards[count++] = card;
        }
    }
    widgets->routes.cards_changed(widgets->routes.user, cards, count);
}

static void reach_widgets_reset(void *capsule)
{
    reach_widgets *widgets = static_cast<reach_widgets *>(capsule);
    if (widgets == nullptr)
    {
        return;
    }
    reach_pressable_reset(&widgets->control_pressable, nullptr);
    reach_draggable_init(&widgets->drag_gesture);
    widgets->placement_pending = false;
    (void)reach_widgets_set_enabled(widgets, 0);
    widgets->drag_index = -1;
    widgets->hovered_index = -1;
    widgets->drag_preview_deadline = 0;
    widgets->analog_hand_epoch_seconds = 0.0;
    widgets->analog_hand_clock_seconds = 0.0;
    widgets->analog_hand_deadline = 0.0;
    for (auto &snap : widgets->snaps)
        snap = {};
}

static constexpr float widget_control_radius_dp = 8.0f;
static constexpr float reach_widgets_source_icon_dp = 16.0f;
static constexpr float reach_widgets_cover_stretch_limit = 2.0f;
static constexpr double reach_widgets_stopwatch_interval = 0.1;
static constexpr double reach_widgets_pomodoro_interval = 1.0;
static constexpr double reach_widgets_drag_preview_delay = 0.08;
static constexpr double reach_widgets_snap_duration = 0.742;
static constexpr uint64_t reach_widgets_card_group_base = 1;
static constexpr uint64_t reach_widgets_hand_group_base =
    reach_widgets_card_group_base + REACH_MAX_DESKTOP_WIDGETS + 1;
static constexpr uint64_t reach_widgets_progress_group_base = reach_widgets_hand_group_base + 6;
static constexpr uint64_t reach_widgets_source_icon_group_base =
    reach_widgets_progress_group_base + 4;
static constexpr uint64_t reach_widgets_media_text_group_base =
    reach_widgets_source_icon_group_base + 3;
static constexpr float reach_widgets_face_ratio = 70.0f / 85.0f;
static constexpr double reach_widgets_hand_travel_seconds = 120.0;

static bool reach_widgets_preview_visible(const reach_widgets *widgets, reach_rect_f32 card)
{
    return widgets->drag_preview_ready && !reach_rect_equal(card, widgets->drag_destination);
}

static reach_rect_f32 reach_widgets_card_at(const reach_widgets *widgets, size_t index, double now)
{
    auto card = widgets->cards[index];
    const auto &snap = widgets->snaps[index];
    if (snap.x.generation != 0)
    {
        card.x = reach_motion_value_at(&snap.x, now);
        card.y = reach_motion_value_at(&snap.y, now);
    }
    return card;
}

static reach_widget_snap reach_widgets_start_snap(reach_rect_f32 from, reach_rect_f32 to,
                                                  reach_rect_f32 area)
{
    static const reach_motion_spec spec = []
    {
        const auto spring = reach_motion_spec_spring(1.0f, 0.60f);
        reach_motion progress = {};
        reach_motion_start_spec_at(&progress, 0, 1, 0, spring, 0);
        return reach_motion_spec_scaled(
            spring, (float)(reach_widgets_snap_duration / progress.duration_seconds));
    }();
    reach_motion progress = {};
    reach_motion_start_spec_at(&progress, 0, 1, 0, spec, reach_motion_now_seconds());
    const auto x = reach_motion_affine(&progress, to.x - from.x, from.x);
    const auto y = reach_motion_affine(&progress, to.y - from.y, from.y);
    const float right = std::max(from.x, area.x + area.width - to.width);
    const float bottom = std::max(from.y, area.y + area.height - to.height);
    return {reach_motion_clamp(&x, area.x, right), reach_motion_clamp(&y, area.y, bottom)};
}

static bool reach_widgets_update_drop(reach_widgets *widgets, float scale)
{
    reach_rect_f32 destination = {};
    const auto &card = widgets->cards[widgets->drag_index];
    const bool resizing = widgets->resizing != 0;
    const bool found =
        widgets->free_size
            ? reach_widgets_find_free_drop(
                  widgets->placement_bounds, card, widgets->drag_occupied, resizing,
                  reach_widget_definition_at(widgets->drag_index)->free.square != 0, scale,
                  &destination)
            : reach_widgets_find_drop(widgets->placement_bounds, card, widgets->drag_occupied,
                                      resizing, scale, &destination);
    if (!found)
    {
        destination = widgets->drag_restore;
    }
    const bool changed =
        !widgets->drag_preview_ready || !reach_rect_equal(destination, widgets->drag_destination);
    widgets->drag_has_destination = found;
    widgets->drag_preview_ready = true;
    widgets->drag_destination = destination;
    widgets->drag_preview_deadline = 0;
    return changed;
}

struct reach_widget_timer
{
    reach_desktop_widget widget;
    double reach_widgets::*deadline;
    double interval;
    bool (*running)(const reach_widgets &widgets);
    void (*advance)(reach_widgets &widgets, double now);
};

static const reach_widget_timer reach_widgets_timers[] = {
    {REACH_WIDGET_STOPWATCH, &reach_widgets::stopwatch_deadline, reach_widgets_stopwatch_interval,
     [](const reach_widgets &w) { return w.stopwatch_running != 0; }, nullptr},
    {REACH_WIDGET_POMODORO, &reach_widgets::productivity_deadline, reach_widgets_pomodoro_interval,
     [](const reach_widgets &w) { return w.pomodoro.running; }, [](reach_widgets &w, double now)
     { w.pomodoro_completed = reach_pomodoro_tick(w.pomodoro, now); }},
};

static bool reach_widgets_timer_active(const reach_widgets &widgets,
                                       const reach_widget_timer &timer)
{
    return (widgets.enabled_mask & (1u << timer.widget)) != 0 && timer.running(widgets);
}

static bool reach_widgets_analog_enabled(const reach_widgets *widgets)
{
    return widgets != nullptr && (widgets->enabled_mask & ((1u << REACH_WIDGET_ANALOG_TIME) |
                                                           (1u << REACH_WIDGET_SQUARE_TIME))) != 0;
}

static void reach_widgets_sync_analog_hands(reach_widgets *widgets, double now)
{
    if (widgets == nullptr)
    {
        return;
    }
    if (!widgets->clock_snapshot.valid)
    {
        widgets->analog_hand_epoch_seconds = 0.0;
        widgets->analog_hand_clock_seconds = 0.0;
        widgets->analog_hand_deadline = 0.0;
        return;
    }
    const auto &clock = widgets->clock_snapshot;
    widgets->analog_hand_epoch_seconds = now;
    widgets->analog_hand_clock_seconds = clock.hour * 3600.0 + clock.minute * 60.0 + clock.second +
                                         clock.millisecond / 1000.0 +
                                         std::max(0.0, now - clock.sampled_seconds);
    widgets->analog_hand_deadline = now + reach_widgets_hand_travel_seconds * 0.5;
}

static void reach_widgets_tick(void *capsule, double, reach_feature_tick_result *out)
{
    reach_widgets *widgets = static_cast<reach_widgets *>(capsule);
    if (widgets == nullptr || out == nullptr)
    {
        return;
    }
    if (widgets->enabled_mask == 0)
        return;
    double now = reach_motion_now_seconds();
    if (widgets->drag_index >= 0 && widgets->drag_preview_deadline > 0 &&
        now >= widgets->drag_preview_deadline &&
        reach_widgets_update_drop(widgets, widgets->dpi_scale))
    {
        out->redraw = 1;
    }
    if (reach_widgets_analog_enabled(widgets) && widgets->analog_hand_deadline > 0.0 &&
        now >= widgets->analog_hand_deadline)
    {
        reach_clock_snapshot_take(widgets->clock, &widgets->clock_snapshot);
        reach_widgets_sync_analog_hands(widgets, now);
        out->redraw = 1;
    }
    for (const auto &timer : reach_widgets_timers)
    {
        if (reach_widgets_timer_active(*widgets, timer) && now >= widgets->*(timer.deadline))
        {
            if (timer.advance != nullptr)
            {
                timer.advance(*widgets, now);
            }
            widgets->*(timer.deadline) = now + timer.interval;
            out->redraw = 1;
        }
    }
}

static int32_t reach_widgets_desktop_open(const void *capsule)
{
    const auto *widgets = static_cast<const reach_widgets *>(capsule);
    return widgets != nullptr && widgets->enabled_mask != 0;
}

static void reach_widgets_desktop_geometry(const void *capsule, reach_feature_surface_geometry *out)
{
    const reach_widgets *widgets = static_cast<const reach_widgets *>(capsule);
    if (widgets == nullptr || out == nullptr)
    {
        return;
    }
    *out = {};
    out->visible_bounds = widgets->desktop_bounds;
    out->envelope_bounds = widgets->desktop_bounds;
    out->deadline_seconds = widgets->drag_preview_deadline;
    if (reach_widgets_analog_enabled(widgets) && widgets->analog_hand_deadline > 0.0 &&
        (out->deadline_seconds <= 0.0 || widgets->analog_hand_deadline < out->deadline_seconds))
    {
        out->deadline_seconds = widgets->analog_hand_deadline;
    }
    for (const auto &timer : reach_widgets_timers)
    {
        if (reach_widgets_timer_active(*widgets, timer))
        {
            const double value = widgets->*(timer.deadline);
            if (value > 0 && (out->deadline_seconds <= 0 || value < out->deadline_seconds))
            {
                out->deadline_seconds = value;
            }
        }
    }
}

static size_t reach_widgets_desktop_input_regions_at(const void *capsule, double now,
                                                     reach_rect_f32 *out_regions,
                                                     size_t max_regions)
{
    const reach_widgets *widgets = static_cast<const reach_widgets *>(capsule);
    if (widgets == nullptr || out_regions == nullptr)
    {
        return 0;
    }
    size_t count = 0;
    for (size_t index = 0; index < REACH_MAX_DESKTOP_WIDGETS && count < max_regions; ++index)
    {
        const auto card = reach_widgets_card_at(widgets, index, now);
        if ((widgets->enabled_mask & (1u << index)) && card.width > 0.0f && card.height > 0.0f)
        {
            out_regions[count++] = card;
        }
    }
    return count;
}

static size_t reach_widgets_desktop_input_regions(const void *capsule, reach_rect_f32 *out_regions,
                                                  size_t max_regions)
{
    return reach_widgets_desktop_input_regions_at(capsule, reach_motion_now_seconds(), out_regions,
                                                  max_regions);
}

static int32_t reach_widgets_desktop_tracking(const void *capsule)
{
    const reach_widgets *widgets = static_cast<const reach_widgets *>(capsule);
    return widgets != nullptr && widgets->drag_index >= 0;
}

enum reach_widget_control
{
    REACH_WIDGET_CONTROL_STOPWATCH_START = 1,
    REACH_WIDGET_CONTROL_STOPWATCH_RESET,
    REACH_WIDGET_CONTROL_POMODORO_START,
    REACH_WIDGET_CONTROL_POMODORO_SKIP,
    REACH_WIDGET_CONTROL_POMODORO_RESET,
    REACH_WIDGET_CONTROL_MEDIA_PREVIOUS,
    REACH_WIDGET_CONTROL_MEDIA_TOGGLE,
    REACH_WIDGET_CONTROL_MEDIA_NEXT,
    REACH_WIDGET_CONTROL_CALENDAR_PREVIOUS,
    REACH_WIDGET_CONTROL_CALENDAR_NEXT
};

enum class reach_widget_control_slot
{
    none,
    header_edges,
    header_end,
    footer_buttons,
    media_row
};

struct reach_widget_controls
{
    uint64_t first;
    int32_t count;
    reach_widget_control_slot slot;
};

static constexpr reach_widget_controls reach_widgets_controls[REACH_MAX_DESKTOP_WIDGETS] = {
    {},
    {},
    {REACH_WIDGET_CONTROL_MEDIA_PREVIOUS, 3, reach_widget_control_slot::media_row},
    {REACH_WIDGET_CONTROL_CALENDAR_PREVIOUS, 2, reach_widget_control_slot::header_end},
    {REACH_WIDGET_CONTROL_STOPWATCH_START, 2, reach_widget_control_slot::footer_buttons},
    {REACH_WIDGET_CONTROL_POMODORO_START, 3, reach_widget_control_slot::footer_buttons},
};

static reach_widget_size reach_widgets_layout_size(const reach_widgets *widgets,
                                                   reach_rect_f32 card, float scale)
{
    if (widgets->free_size)
    {
        return REACH_WIDGET_SIZE_LARGE;
    }
    const auto small = reach_widget_size_dimensions(REACH_WIDGET_SIZE_SMALL);
    if (card.width <= small.width * scale + 1.0f)
    {
        return REACH_WIDGET_SIZE_SMALL;
    }
    return card.height <= small.height * scale + 1.0f ? REACH_WIDGET_SIZE_MEDIUM
                                                      : REACH_WIDGET_SIZE_LARGE;
}

static bool reach_widgets_compact_calendar(int32_t widget, reach_widget_size size)
{
    return widget == REACH_WIDGET_CALENDAR && size == REACH_WIDGET_SIZE_SMALL;
}

static reach_widget_chrome reach_widgets_chrome_for(int32_t widget, reach_widget_size size,
                                                    reach_rect_f32 card, float scale)
{
    return reach_widgets_compact_calendar(widget, size)
               ? reach_widgets_compact_chrome(card, scale)
               : reach_widgets_chrome(card, scale,
                                      reach_widgets_controls[widget].slot ==
                                          reach_widget_control_slot::footer_buttons);
}

static reach_rect_f32 reach_widgets_control_bounds(const reach_widget_chrome &chrome,
                                                   const reach_widget_controls &controls,
                                                   int32_t button, float scale)
{
    if (controls.slot == reach_widget_control_slot::header_edges)
    {
        const float edge_width = 20.0f * scale;
        const float x =
            button == 0 ? chrome.header.x : chrome.header.x + chrome.header.width - edge_width;
        return {x, chrome.header.y, edge_width, chrome.header.height};
    }
    if (controls.slot == reach_widget_control_slot::header_end)
    {
        const float cell_width = 20.0f * scale;
        const float gap = 4.0f * scale;
        const float right = chrome.header.x + chrome.header.width;
        const float x = button == 0 ? right - cell_width * 2.0f - gap : right - cell_width;
        return {x, chrome.header.y, cell_width, chrome.header.height};
    }
    const auto &footer = chrome.footer;
    const float cell = footer.width / controls.count;
    const float gap = 8.0f * scale;
    return {footer.x + button * cell + gap * 0.5f, footer.y, cell - gap, footer.height};
}

struct reach_widget_media_layout
{
    reach_rect_f32 cover;
    bool cover_fills_top;
    reach_rect_f32 source_icon;
    reach_rect_f32 title;
    reach_rect_f32 artist;
    reach_rect_f32 album;
    reach_rect_f32 progress;
    reach_rect_f32 duration;
    reach_rect_f32 buttons[3];
};

static reach_widget_media_layout reach_widgets_media_layout(reach_rect_f32 card,
                                                            reach_widget_size size,
                                                            const reach_now_playing_snapshot &media,
                                                            float scale)
{
    const bool has_cover = media.cover_image_id != 0;
    const bool small = size == REACH_WIDGET_SIZE_SMALL;
    bool has_album = !small && media.album[0] != 0 && !reach_utf16_equal(media.album, media.title);
    bool has_progress = media.timeline.duration_seconds > 0.0;
    const float inset = 16.0f * scale;
    const float side_button = 28.0f * scale;
    reach_widget_media_layout layout = {};
    float text_x = card.x + inset;
    float text_y = 0.0f;
    float play_button = side_button;
    float gap = 12.0f * scale;
    float row_x = 0.0f;
    float row_center = 0.0f;
    if (small)
    {
        if (has_cover)
        {
            layout.cover = {card.x, card.y, card.width, 104.0f * scale};
            layout.cover_fills_top = media.cover_width <= 0 || media.cover_height <= 0 ||
                                     std::max(layout.cover.width / (float)media.cover_width,
                                              layout.cover.height / (float)media.cover_height) <=
                                         reach_widgets_cover_stretch_limit;
            if (!layout.cover_fills_top)
            {
                const float extent = 60.0f * scale;
                layout.cover = {card.x + inset, card.y + 12.0f * scale, extent, extent};
            }
        }
        text_y = card.y + 75.0f * scale;
        row_x = card.x + (card.width - 3.0f * side_button - 2.0f * gap) * 0.5f;
        row_center = card.y + 139.0f * scale;
    }
    else
    {
        const float side = std::min(card.height - 2.0f * inset, card.width * 0.4f);
        const float top = card.y + (card.height - side) * 0.5f;
        if (has_cover)
        {
            layout.cover = {card.x + inset, top, side, side};
            text_x += side + inset;
        }
        play_button = 32.0f * scale;
        gap = 8.0f * scale;
        const float available = card.height - 2.0f * inset;
        const float album_height = 18.0f * scale;
        const float progress_height = 24.0f * scale;
        float needed = 85.0f * scale;
        has_progress = has_progress && needed + progress_height <= available;
        needed += has_progress ? progress_height : 0.0f;
        has_album = has_album && needed + album_height <= available;
        needed += has_album ? album_height : 0.0f;
        const float column = std::max(side, needed);
        const float column_top = card.y + (card.height - column) * 0.5f;
        text_y = column_top + 8.0f * scale;
        row_x = text_x - 6.0f * scale;
        row_center = column_top + column - play_button * 0.5f;
    }
    const float text_width = card.x + card.width - inset - text_x;
    layout.title = {text_x, text_y, text_width, 20.0f * scale};
    const float icon_extent = reach_widgets_source_icon_dp * scale;
    const float icon_inset = small ? 12.0f * scale : inset;
    layout.source_icon = {card.x + card.width - icon_inset - icon_extent, card.y + icon_inset,
                          icon_extent, icon_extent};
    if (text_y < layout.source_icon.y + icon_extent)
    {
        layout.title.width -= icon_extent + 8.0f * scale;
    }
    layout.artist = {text_x, text_y + 19.0f * scale, text_width, 18.0f * scale};
    if (has_album)
    {
        layout.album = {text_x, text_y + 37.0f * scale, text_width, 18.0f * scale};
    }
    if (has_progress && small)
    {
        layout.progress = {text_x, card.y + 117.0f * scale, text_width, 4.0f * scale};
    }
    else if (has_progress)
    {
        const float label_width =
            (media.timeline.duration_seconds >= 3600.0 ? 44.0f : 30.0f) * scale;
        const float label_height = 14.0f * scale;
        const float track_height = 4.0f * scale;
        const float track_center = row_center - play_button * 0.5f - 15.0f * scale;
        const float label_x = text_x + text_width - label_width;
        const float row_end = row_x + 2.0f * side_button + play_button + 2.0f * gap;
        const bool beside_buttons = label_x >= row_end;
        const float label_center = beside_buttons ? row_center : track_center;
        layout.duration = {label_x, label_center - label_height * 0.5f, label_width, label_height};
        layout.progress = {text_x, track_center - track_height * 0.5f,
                           beside_buttons ? text_width : text_width - label_width - 8.0f * scale,
                           track_height};
    }
    for (int32_t button = 0; button < 3; ++button)
    {
        const float extent = button == 1 ? play_button : side_button;
        layout.buttons[button] = {row_x, row_center - extent * 0.5f, extent, extent};
        row_x += extent + gap;
    }
    return layout;
}

static uint64_t reach_widgets_control_target(const reach_widgets *widgets, float x, float y)
{
    const int32_t index = widgets->drag_index;
    if (index < 0 || widgets->resizing ||
        (index == REACH_WIDGET_NOW_PLAYING && !widgets->media_snapshot.has_session) ||
        (index == REACH_WIDGET_CALENDAR && !widgets->clock_snapshot.valid))
    {
        return REACH_PRESSABLE_TARGET_NONE;
    }

    const auto size = reach_widgets_layout_size(widgets, widgets->cards[index], widgets->dpi_scale);
    const auto controls = reach_widgets_controls[index];
    const auto chrome =
        reach_widgets_chrome_for(index, size, widgets->cards[index], widgets->dpi_scale);
    const auto media = reach_widgets_media_layout(widgets->cards[index], size,
                                                  widgets->media_snapshot, widgets->dpi_scale);
    for (int32_t button = 0; button < controls.count; ++button)
    {
        if (index == REACH_WIDGET_NOW_PLAYING)
        {
            const int32_t enabled[3] = {widgets->media_snapshot.previous_enabled,
                                        widgets->media_snapshot.play_pause_enabled,
                                        widgets->media_snapshot.next_enabled};
            if (button < 3 && !enabled[button])
            {
                continue;
            }
        }
        const auto bounds =
            controls.slot == reach_widget_control_slot::media_row
                ? media.buttons[button]
                : reach_widgets_control_bounds(chrome, controls, button, widgets->dpi_scale);
        if (reach_rect_contains(bounds, x, y))
        {
            return controls.first + button;
        }
    }
    return REACH_PRESSABLE_TARGET_NONE;
}

static reach_widget_size reach_widgets_closest_size(size_t index, float width, float height)
{
    const auto *definition = reach_widget_definition_at(index);
    auto closest = definition->default_size;
    float best = std::numeric_limits<float>::infinity();
    for (int32_t candidate = 0; candidate < REACH_WIDGET_SIZE_COUNT; ++candidate)
    {
        const auto size = static_cast<reach_widget_size>(candidate);
        if (!reach_widget_offers_size(definition, size))
        {
            continue;
        }
        const auto dimensions = reach_widget_size_dimensions(size);
        const float dx = dimensions.width - width;
        const float dy = dimensions.height - height;
        const float distance = dx * dx + dy * dy;
        if (distance < best)
        {
            best = distance;
            closest = size;
        }
    }
    return closest;
}

static reach_rect_f32 reach_widgets_free_resize(size_t index, reach_rect_f32 card, float dx,
                                                float dy, reach_rect_f32 area, float scale)
{
    const auto &free = reach_widget_definition_at(index)->free;
    const float maximum_width = std::min(free.maximum.width * scale, area.x + area.width - card.x);
    const float maximum_height =
        std::min(free.maximum.height * scale, area.y + area.height - card.y);
    const float minimum_width = std::min(free.minimum.width * scale, maximum_width);
    const float minimum_height = std::min(free.minimum.height * scale, maximum_height);
    if (free.square)
    {
        const float maximum = std::min(maximum_width, maximum_height);
        const float side = std::clamp(std::max(card.width + dx, card.height + dy),
                                      std::min(minimum_width, maximum), maximum);
        card.width = side;
        card.height = side;
        return card;
    }
    card.width = std::clamp(card.width + dx, minimum_width, maximum_width);
    card.height = std::clamp(card.height + dy, minimum_height, maximum_height);
    return card;
}

static bool reach_widgets_update_drag(reach_widgets *widgets, float x, float y, float scale)
{
    reach_draggable_result gesture = {};
    reach_draggable_update(&widgets->drag_gesture, static_cast<int32_t>(std::lround(x)),
                           static_cast<int32_t>(std::lround(y)), &gesture);
    if (!gesture.moved)
    {
        return false;
    }
    const bool started = gesture.started != 0;
    if (started)
    {
        reach_pressable_result ignored = {};
        reach_pressable_disarm(&widgets->control_pressable, nullptr, &ignored);
    }

    const float dx = x - static_cast<float>(widgets->drag_gesture.start_x);
    const float dy = y - static_cast<float>(widgets->drag_gesture.start_y);
    const int32_t index = widgets->drag_index;
    const auto &area = widgets->placement_bounds;
    const float right = area.x + area.width;
    const float bottom = area.y + area.height;
    auto card = widgets->drag_origin;
    if (widgets->resizing && widgets->free_size)
    {
        card = reach_widgets_free_resize(index, card, dx, dy, area, scale);
    }
    else if (widgets->resizing)
    {
        const auto size = reach_widgets_closest_size(index, (card.width + dx) / scale,
                                                     (card.height + dy) / scale);
        const auto dimensions = reach_widget_size_dimensions(size);
        card.width = dimensions.width * scale;
        card.height = dimensions.height * scale;
    }
    else
    {
        card.x = std::clamp(card.x + dx, area.x, std::max(area.x, right - card.width));
        card.y = std::clamp(card.y + dy, area.y, std::max(area.y, bottom - card.height));
    }
    const bool changed = !reach_rect_equal(widgets->cards[index], card);
    widgets->cards[index] = card;
    return started || changed;
}

static bool reach_widgets_resizable(const reach_widgets *widgets, size_t index)
{
    if (widgets->free_size)
    {
        return true;
    }
    const uint32_t sizes = reach_widget_definition_at(index)->sizes;
    return (sizes & (sizes - 1u)) != 0;
}

static int32_t reach_widgets_desktop_wants_pointer_move(const void *capsule)
{
    if (reach_widgets_desktop_tracking(capsule))
    {
        return 1;
    }
    const auto *widgets = static_cast<const reach_widgets *>(capsule);
    for (size_t index = 0; widgets != nullptr && index < REACH_MAX_DESKTOP_WIDGETS; ++index)
    {
        if ((widgets->enabled_mask & (1u << index)) != 0 && reach_widgets_resizable(widgets, index))
        {
            return 1;
        }
    }
    return 0;
}

static int32_t reach_widgets_index_at(const reach_widgets *widgets, float x, float y, double now,
                                      bool settled = false)
{
    for (int32_t index = REACH_MAX_DESKTOP_WIDGETS - 1; index >= 0; --index)
    {
        const auto card =
            settled ? widgets->cards[index] : reach_widgets_card_at(widgets, index, now);
        if ((widgets->enabled_mask & (1u << index)) != 0 && reach_rect_contains(card, x, y))
        {
            return index;
        }
    }
    return -1;
}

static bool reach_widgets_set_hovered(reach_widgets *widgets, int32_t index)
{
    const bool changed = widgets->hovered_index != index;
    widgets->hovered_index = index;
    return changed;
}

static void reach_widgets_desktop_pointer(void *capsule, const reach_pointer_event *event,
                                          reach_capsule_pointer_result *out)
{
    if (out == nullptr)
    {
        return;
    }
    *out = {};
    reach_widgets *widgets = static_cast<reach_widgets *>(capsule);
    if (widgets == nullptr || event == nullptr)
    {
        return;
    }
    float scale = widgets->dpi_scale > 0.0f ? widgets->dpi_scale : 1.0f;
    float x = (float)event->x;
    float y = (float)event->y;
    if (event->coordinate_space == REACH_POINTER_COORDINATE_SCREEN)
    {
        x -= widgets->desktop_bounds.x;
        y -= widgets->desktop_bounds.y;
    }
    if (event->kind == REACH_POINTER_EVENT_DOWN && event->button == REACH_POINTER_BUTTON_PRIMARY)
    {
        const double now = reach_motion_now_seconds();
        const int32_t index = reach_widgets_index_at(widgets, x, y, now);
        if (index >= 0)
        {
            const auto card = reach_widgets_card_at(widgets, index, now);
            widgets->drag_index = index;
            reach_draggable_init(&widgets->drag_gesture);
            reach_draggable_begin(&widgets->drag_gesture, static_cast<uint64_t>(index),
                                  static_cast<int32_t>(std::lround(x)),
                                  static_cast<int32_t>(std::lround(y)));
            widgets->drag_restore = widgets->cards[index];
            widgets->drag_origin = card;
            widgets->cards[index] = card;
            out->redraw = reach_motion_active_at(&widgets->snaps[index].x, now) ||
                          reach_motion_active_at(&widgets->snaps[index].y, now);
            widgets->snaps[index] = {};
            const auto size = reach_widgets_layout_size(widgets, widgets->cards[index], scale);
            const auto chrome = reach_widgets_chrome_for(index, size, widgets->cards[index], scale);
            widgets->resizing =
                reach_widgets_resizable(widgets, index) && reach_rect_contains(chrome.resize, x, y);
            widgets->drag_has_destination = false;
            widgets->drag_preview_ready = false;
            widgets->drag_preview_deadline = 0;
            widgets->drag_interrupted = false;
            widgets->drag_occupied.clear();
            for (int32_t other = 0; other < REACH_MAX_DESKTOP_WIDGETS; ++other)
            {
                const auto &card = widgets->cards[other];
                if (other != index && (widgets->enabled_mask & (1u << other)) != 0 &&
                    card.width > 0 && card.height > 0)
                {
                    widgets->drag_occupied.push_back(card);
                }
            }
            if (!widgets->resizing)
            {
                reach_pressable_result press = {};
                reach_pressable_press(&widgets->control_pressable, event->button,
                                      reach_widgets_control_target(widgets, x, y),
                                      REACH_PRESSABLE_FEEDBACK_NONE, nullptr, &press);
            }
            out->handled = 1;
            out->capture = 1;
            out->sync_pointer_subscriptions = 1;
            return;
        }
    }
    if (widgets->drag_index < 0)
    {
        if (event->kind == REACH_POINTER_EVENT_MOVE)
        {
            out->redraw = reach_widgets_set_hovered(
                widgets, reach_widgets_index_at(widgets, x, y, reach_motion_now_seconds()));
        }
        else if (event->kind == REACH_POINTER_EVENT_LEAVE)
        {
            out->redraw = reach_widgets_set_hovered(widgets, -1);
        }
        return;
    }
    int32_t index = widgets->drag_index;
    if (event->kind == REACH_POINTER_EVENT_MOVE)
    {
        out->handled = 1;
        if (widgets->drag_interrupted)
            return;
        if (!reach_draggable_moved(&widgets->drag_gesture))
        {
            reach_pressable_result press = {};
            reach_pressable_update(&widgets->control_pressable,
                                   reach_widgets_control_target(widgets, x, y), &press);
        }
        if (!reach_widgets_update_drag(widgets, x, y, scale))
            return;

        widgets->drag_preview_deadline =
            reach_motion_now_seconds() + reach_widgets_drag_preview_delay;
        out->redraw = 1;
        return;
    }
    if (event->kind == REACH_POINTER_EVENT_UP || event->kind == REACH_POINTER_EVENT_CANCEL)
    {
        reach_pressable_result press = {};
        if (event->kind == REACH_POINTER_EVENT_UP && !widgets->drag_interrupted)
        {
            reach_widgets_update_drag(widgets, x, y, scale);
            if (reach_draggable_moved(&widgets->drag_gesture))
            {
                reach_widgets_update_drop(widgets, scale);
            }
            reach_pressable_release(&widgets->control_pressable, REACH_POINTER_BUTTON_PRIMARY,
                                    reach_widgets_control_target(widgets, x, y), nullptr, &press);
        }
        else
        {
            reach_pressable_cancel(&widgets->control_pressable, nullptr, &press);
        }
        if (press.activated)
        {
            double now = reach_motion_now_seconds();
            if (press.activated_target == REACH_WIDGET_CONTROL_STOPWATCH_RESET)
            {
                widgets->stopwatch_elapsed = 0.0;
                widgets->stopwatch_running = 0;
                widgets->stopwatch_deadline = 0.0;
            }
            else if (press.activated_target == REACH_WIDGET_CONTROL_STOPWATCH_START &&
                     widgets->stopwatch_running)
            {
                widgets->stopwatch_elapsed += now - widgets->stopwatch_started;
                widgets->stopwatch_running = 0;
                widgets->stopwatch_deadline = 0.0;
            }
            else if (press.activated_target == REACH_WIDGET_CONTROL_STOPWATCH_START)
            {
                widgets->stopwatch_started = now;
                widgets->stopwatch_deadline = now + reach_widgets_stopwatch_interval;
                widgets->stopwatch_running = 1;
            }
            else if (press.activated_target >= REACH_WIDGET_CONTROL_POMODORO_START &&
                     press.activated_target <= REACH_WIDGET_CONTROL_POMODORO_RESET)
            {
                if (press.activated_target == REACH_WIDGET_CONTROL_POMODORO_RESET)
                    widgets->pomodoro = {};
                else if (press.activated_target == REACH_WIDGET_CONTROL_POMODORO_SKIP)
                    reach_pomodoro_advance(widgets->pomodoro, false);
                else
                    reach_pomodoro_toggle(widgets->pomodoro, now);
                widgets->productivity_deadline = now + reach_widgets_pomodoro_interval;
                widgets->pomodoro_completed = false;
            }
            else if (press.activated_target >= REACH_WIDGET_CONTROL_MEDIA_PREVIOUS &&
                     press.activated_target <= REACH_WIDGET_CONTROL_MEDIA_NEXT)
            {
                static const reach_now_playing_action actions[] = {
                    REACH_NOW_PLAYING_ACTION_PREVIOUS, REACH_NOW_PLAYING_ACTION_PLAY_PAUSE,
                    REACH_NOW_PLAYING_ACTION_NEXT};
                out->action.kind = REACH_FEATURE_ACTION_MEDIA_CONTROL;
                out->action.id =
                    actions[press.activated_target - REACH_WIDGET_CONTROL_MEDIA_PREVIOUS];
            }
            else if (press.activated_target == REACH_WIDGET_CONTROL_CALENDAR_PREVIOUS ||
                     press.activated_target == REACH_WIDGET_CONTROL_CALENDAR_NEXT)
            {
                const int32_t delta =
                    press.activated_target == REACH_WIDGET_CONTROL_CALENDAR_PREVIOUS ? -1 : 1;
                widgets->calendar_month_offset =
                    std::clamp(widgets->calendar_month_offset + delta, -1200, 1200);
            }
        }
        const bool drag_moved = reach_draggable_moved(&widgets->drag_gesture) != 0;
        reach_draggable_end(&widgets->drag_gesture, nullptr);
        if (drag_moved)
        {
            auto &card = widgets->cards[index];
            const auto from = card;
            card = widgets->drag_restore;
            if (event->kind == REACH_POINTER_EVENT_UP && widgets->drag_has_destination &&
                !reach_rect_equal(widgets->drag_destination, card))
            {
                const auto &destination = widgets->drag_destination;
                reach_widget_placement_intent intent = {
                    static_cast<size_t>(index),
                    {static_cast<int32_t>(std::lround(destination.x / scale)),
                     static_cast<int32_t>(std::lround(destination.y / scale)),
                     static_cast<int32_t>(std::lround(destination.width / scale)),
                     static_cast<int32_t>(std::lround(destination.height / scale))}};
                const auto &saved = widgets->placements[index];
                if (!widgets->resizing &&
                    reach_widget_accepts_dimensions(reach_widget_definition_at(index), saved.width,
                                                    saved.height))
                {
                    intent.placement.width = saved.width;
                    intent.placement.height = saved.height;
                }
                widgets->pending_placement = intent;
                widgets->previous_placement_bounds = card;
                widgets->placement_pending = true;
                card = destination;
                out->action.kind = REACH_FEATURE_ACTION_COMMIT_CONFIG;
            }
            if (event->kind == REACH_POINTER_EVENT_UP && (from.x != card.x || from.y != card.y))
            {
                widgets->snaps[index] =
                    reach_widgets_start_snap(from, card, widgets->placement_bounds);
            }
        }
        else if (!widgets->drag_interrupted)
        {
            widgets->cards[index] = widgets->drag_restore;
        }
        widgets->drag_index = -1;
        widgets->drag_preview_deadline = 0;
        reach_widgets_set_hovered(
            widgets, event->kind == REACH_POINTER_EVENT_UP
                         ? reach_widgets_index_at(widgets, x, y, reach_motion_now_seconds(), true)
                         : -1);
        out->relayout = widgets->layout_dirty;
        out->handled = 1;
        out->capture = -1;
        out->sync_pointer_subscriptions = 1;
        out->redraw = 1;
    }
}

const reach_feature_capsule_ops *reach_widgets_desktop_capsule_ops(void)
{
    static const reach_feature_capsule_ops ops = []
    {
        reach_feature_capsule_ops ops = {};
        ops.reset = reach_widgets_reset;
        ops.tick = reach_widgets_tick;
        ops.is_open = reach_widgets_desktop_open;
        ops.wants_pointer_move = reach_widgets_desktop_wants_pointer_move;
        ops.handle_pointer = reach_widgets_desktop_pointer;
        ops.pointer_sequence_active = reach_widgets_desktop_tracking;
        ops.input_regions = reach_widgets_desktop_input_regions;
        ops.surface_geometry = reach_widgets_desktop_geometry;
        ops.pointer_capture_active = reach_widgets_desktop_tracking;
        ops.input_regions_at = reach_widgets_desktop_input_regions_at;
        return ops;
    }();
    return &ops;
}

reach_result reach_widgets_create(reach_widgets **out_widgets)
{
    if (out_widgets == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_widgets = new (std::nothrow) reach_widgets();
    if (*out_widgets == nullptr)
    {
        return REACH_ERROR;
    }
    (*out_widgets)->drag_index = -1;
    (*out_widgets)->hovered_index = -1;
    reach_motion_set(&(*out_widgets)->presence, 1.0f);
    reach_pressable_init(&(*out_widgets)->control_pressable);
    reach_draggable_init(&(*out_widgets)->drag_gesture);
    return REACH_OK;
}

void reach_widgets_destroy(reach_widgets *widgets)
{
    reach_widgets_attach_services(widgets, nullptr, nullptr, nullptr, nullptr);
    delete widgets;
}

void reach_widgets_attach_services(reach_widgets *widgets, reach_system_stats *stats,
                                   reach_now_playing_service *now_playing, reach_clock *clock,
                                   reach_icon_service *icons)
{
    if (widgets == nullptr)
    {
        return;
    }
    if (widgets->stats != stats && (widgets->enabled_mask & (1u << REACH_WIDGET_SYSTEM)))
    {
        reach_system_stats_release_monitor(widgets->stats);
        reach_system_stats_acquire_monitor(stats);
        reach_system_stats_snapshot_take(stats, &widgets->stats_snapshot);
    }
    widgets->stats = stats;
    widgets->clock = clock;
    widgets->icons = icons;
    if (widgets->now_playing != now_playing)
    {
        widgets->now_playing = now_playing;
        widgets->media_snapshot = {};
        (void)reach_widgets_refresh_media(widgets);
    }
}

static int32_t reach_widgets_source_icon_size_px(float scale)
{
    return static_cast<int32_t>(std::lround(reach_widgets_source_icon_dp * scale));
}

void reach_widgets_touch_icons(reach_widgets *widgets, float dpi_scale)
{
    if (widgets == nullptr || widgets->icons == nullptr || !widgets->media_snapshot.has_session ||
        widgets->media_snapshot.icon_ref[0] == 0)
    {
        return;
    }
    reach_icon_service_touch_monochrome(widgets->icons, widgets->media_snapshot.icon_ref,
                                        reach_widgets_source_icon_size_px(dpi_scale));
}

void reach_widgets_set_routes(reach_widgets *widgets, const reach_widgets_routes *routes)
{
    if (widgets != nullptr)
    {
        widgets->routes = routes != nullptr ? *routes : reach_widgets_routes{};
    }
}

void reach_widgets_bind_placement_writer(reach_widgets *widgets,
                                         reach_widget_placement_writer writer)
{
    if (widgets != nullptr)
    {
        widgets->placement_writer = writer;
    }
}

reach_result reach_widgets_commit_placement(reach_widgets *widgets)
{
    if (widgets == nullptr || !widgets->placement_pending)
    {
        return REACH_INVALID_ARGUMENT;
    }
    widgets->placement_pending = false;

    const auto &intent = widgets->pending_placement;
    const auto &writer = widgets->placement_writer;
    const reach_result result =
        writer.submit != nullptr ? writer.submit(writer.context, &intent) : REACH_NOT_IMPLEMENTED;
    if (result == REACH_OK)
    {
        widgets->placements[intent.index] = intent.placement;
    }
    else
    {
        widgets->cards[intent.index] = widgets->previous_placement_bounds;
        widgets->snaps[intent.index] = {};
    }
    reach_widgets_publish_cards(widgets);
    return result;
}

int32_t reach_widgets_set_stats(reach_widgets *widgets, const reach_system_stats_snapshot *stats)
{
    if (!(widgets->enabled_mask & (1u << REACH_WIDGET_SYSTEM)))
    {
        return 0;
    }
    const auto &previous = widgets->stats_snapshot;
    const bool changed =
        previous.valid != stats->valid || previous.cpu_percent != stats->cpu_percent ||
        previous.memory_percent != stats->memory_percent ||
        previous.cpu_clock_mhz != stats->cpu_clock_mhz ||
        previous.memory_speed_mt_s != stats->memory_speed_mt_s ||
        previous.gpu_available != stats->gpu_available ||
        previous.gpu_percent != stats->gpu_percent ||
        previous.gpu_clock_mhz != stats->gpu_clock_mhz ||
        previous.gpu_clock_max_mhz != stats->gpu_clock_max_mhz ||
        previous.gpu_temperature_available != stats->gpu_temperature_available ||
        previous.gpu_temperature_c != stats->gpu_temperature_c ||
        previous.vram_available != stats->vram_available ||
        previous.vram_percent != stats->vram_percent ||
        previous.dedicated_gpu_present != stats->dedicated_gpu_present ||
        previous.gpu_integrated != stats->gpu_integrated ||
        previous.network_received_bytes_per_second != stats->network_received_bytes_per_second ||
        previous.network_sent_bytes_per_second != stats->network_sent_bytes_per_second;
    if (changed)
    {
        widgets->stats_snapshot = *stats;
    }
    return changed;
}

int32_t reach_widgets_refresh_media(reach_widgets *widgets)
{
    if (!(widgets->enabled_mask & (1u << REACH_WIDGET_NOW_PLAYING)))
    {
        return 0;
    }
    reach_now_playing_snapshot snapshot = {};
    reach_now_playing_service_snapshot(widgets->now_playing, &snapshot);
    if (widgets->media_snapshot.generation == snapshot.generation)
    {
        return 0;
    }
    widgets->media_snapshot = snapshot;
    return 1;
}

int32_t reach_widgets_set_placement(reach_widgets *widgets, size_t index,
                                    reach_config_widget_placement placement)
{
    if (widgets == nullptr || index >= REACH_MAX_DESKTOP_WIDGETS ||
        std::memcmp(&widgets->placements[index], &placement, sizeof(placement)) == 0)
    {
        return 0;
    }
    widgets->placements[index] = placement;
    widgets->layout_dirty = true;
    return 1;
}

int32_t reach_widgets_set_enabled(reach_widgets *widgets, uint32_t mask)
{
    if (widgets == nullptr || widgets->enabled_mask == (mask & REACH_DESKTOP_WIDGET_MASK))
    {
        return 0;
    }
    const uint32_t previous = widgets->enabled_mask;
    widgets->enabled_mask = mask & REACH_DESKTOP_WIDGET_MASK;
    widgets->layout_dirty = true;

    const uint32_t changed = previous ^ widgets->enabled_mask;
    if (changed & (1u << REACH_WIDGET_SYSTEM))
    {
        if (widgets->enabled_mask & (1u << REACH_WIDGET_SYSTEM))
        {
            reach_system_stats_acquire_monitor(widgets->stats);
            reach_system_stats_snapshot_take(widgets->stats, &widgets->stats_snapshot);
        }
        else
        {
            reach_system_stats_release_monitor(widgets->stats);
            widgets->stats_snapshot = {};
        }
    }

    if (changed & (1u << REACH_WIDGET_NOW_PLAYING))
    {
        widgets->media_snapshot = {};
        (void)reach_widgets_refresh_media(widgets);
    }
    if (widgets->enabled_mask == 0)
    {
        reach_widgets_publish_cards(widgets);
    }
    return 1;
}

int32_t reach_widgets_set_glass(reach_widgets *widgets, uint32_t mask)
{
    if (widgets == nullptr || widgets->glass_mask == (mask & REACH_DESKTOP_WIDGET_MASK))
    {
        return 0;
    }
    widgets->glass_mask = mask & REACH_DESKTOP_WIDGET_MASK;
    return 1;
}

int32_t reach_widgets_set_free_size(reach_widgets *widgets, int32_t free_size)
{
    if (widgets == nullptr || widgets->free_size == (free_size != 0))
    {
        return 0;
    }
    widgets->free_size = free_size != 0;
    widgets->layout_dirty = true;
    return 1;
}

int32_t reach_widgets_set_desktop_hidden(reach_widgets *widgets, int32_t hidden)
{
    if (widgets == nullptr || widgets->desktop_hidden == (hidden != 0))
    {
        return 0;
    }
    widgets->desktop_hidden = hidden != 0;
    reach_motion_animate_spec_to_at(&widgets->presence, widgets->desktop_hidden ? 0.0f : 1.0f,
                                    reach_motion_preset_spec(widgets->desktop_hidden
                                                                 ? REACH_MOTION_PRESET_FADE_OUT
                                                                 : REACH_MOTION_PRESET_FADE_IN),
                                    reach_motion_now_seconds());
    return 1;
}

int32_t reach_widgets_arrange_desktop(reach_widgets *widgets, reach_rect_f32 monitor,
                                      float dpi_scale)
{
    if (widgets == nullptr)
    {
        return 0;
    }
    reach_clock_snapshot_take(widgets->clock, &widgets->clock_snapshot);
    reach_widgets_sync_analog_hands(widgets, reach_motion_now_seconds());
    const float scale = dpi_scale > 0.0f ? dpi_scale : 1.0f;
    if (widgets->media_snapshot.has_session && widgets->icons != nullptr &&
        widgets->media_snapshot.icon_ref[0] != 0)
    {
        reach_icon_service_prefetch_monochrome(widgets->icons, widgets->media_snapshot.icon_ref,
                                               reach_widgets_source_icon_size_px(scale));
    }
    const reach_rect_f32 available = reach_desktop_available_rect(monitor, scale);
    const float right_edge = REACH_SHELL_EDGE_INSET * scale;
    const reach_rect_f32 placement_bounds = reach_desktop_placement_rect(available, scale);
    const bool bounds_changed = !reach_rect_equal(widgets->desktop_bounds, monitor) ||
                                !reach_rect_equal(widgets->placement_bounds, placement_bounds) ||
                                widgets->dpi_scale != scale;
    widgets->desktop_bounds = monitor;
    widgets->placement_bounds = placement_bounds;
    widgets->dpi_scale = scale;
    widgets->layout_dirty |= bounds_changed;
    if (widgets->drag_index >= 0 && bounds_changed)
    {
        widgets->drag_interrupted = true;
        reach_draggable_init(&widgets->drag_gesture);
        widgets->drag_preview_ready = false;
        widgets->drag_preview_deadline = 0;
        reach_pressable_reset(&widgets->control_pressable, nullptr);
    }
    if ((widgets->drag_index >= 0 && !widgets->drag_interrupted) || !widgets->layout_dirty)
        return 0;
    widgets->layout_dirty = false;
    reach_widget_layout_item items[REACH_MAX_DESKTOP_WIDGETS] = {};
    for (size_t index = 0; index < REACH_MAX_DESKTOP_WIDGETS; ++index)
    {
        const auto &placement = widgets->placements[index];
        const auto &definition = *reach_widget_definition_at(index);
        const auto dimensions =
            widgets->free_size
                ? reach_widget_free_dimensions_from_saved(&definition, placement.width,
                                                          placement.height)
                : reach_widget_size_dimensions(
                      reach_widget_size_from_saved(&definition, placement.width, placement.height));
        const auto smallest =
            widgets->free_size
                ? definition.free.minimum
                : reach_widget_size_dimensions(reach_widget_size_from_saved(&definition, 1, 1));
        auto &item = items[index];
        item.enabled = (widgets->enabled_mask & (1u << index)) != 0;
        item.custom = placement.width > 0 && placement.x >= 0 && placement.y >= 0;
        item.preferred = {placement.x * scale, placement.y * scale, dimensions.width * scale,
                          dimensions.height * scale};
        item.minimum = {smallest.width * scale, smallest.height * scale};
    }
    reach_rect_f32 arranged[REACH_MAX_DESKTOP_WIDGETS] = {};
    constexpr float automatic_margin_dp = 20.0f;
    const float margin = automatic_margin_dp * scale;
    const reach_rect_f32 automatic = {available.x + margin, available.y + margin,
                                      std::max(0.0f, available.width - margin - right_edge),
                                      std::max(0.0f, available.height - 2 * margin)};
    const float gap =
        (widgets->free_size ? reach_widgets_free_gap_dp : reach_widgets_gap_dp) * scale;
    const float small_side = reach_widget_size_dimensions(REACH_WIDGET_SIZE_SMALL).width * scale;
    const float medium_width = reach_widget_size_dimensions(REACH_WIDGET_SIZE_MEDIUM).width * scale;
    const float right = automatic.x + automatic.width;
    const float top = automatic.y;
    const float second_row = top + small_side + gap;
    if (!widgets->free_size)
    {
        for (size_t index = 0; index < REACH_MAX_DESKTOP_WIDGETS; ++index)
        {
            if (!items[index].enabled || items[index].custom)
            {
                continue;
            }
            switch (index)
            {
            case REACH_WIDGET_SYSTEM:
                items[index].preferred.x = right - medium_width;
                items[index].preferred.y = top;
                items[index].anchored = true;
                break;
            case REACH_WIDGET_STOPWATCH:
                items[index].preferred.x = right - medium_width - gap - small_side;
                items[index].preferred.y = top;
                items[index].anchored = true;
                break;
            case REACH_WIDGET_SQUARE_TIME:
                items[index].preferred.x = right - small_side;
                items[index].preferred.y = second_row;
                items[index].anchored = true;
                break;
            case REACH_WIDGET_NOW_PLAYING:
                items[index].preferred.x = right - small_side * 2.0f - gap;
                items[index].preferred.y = second_row;
                items[index].anchored = true;
                break;
            case REACH_WIDGET_CALENDAR:
                items[index].preferred.x = right - small_side * 3.0f - gap * 2.0f;
                items[index].preferred.y = second_row;
                items[index].anchored = true;
                break;
            default:
                break;
            }
        }
    }
    (void)reach_widgets_pack(placement_bounds, automatic, items, REACH_MAX_DESKTOP_WIDGETS, gap,
                             arranged);
    bool changed = std::memcmp(arranged, widgets->cards, sizeof(arranged)) != 0;
    for (size_t index = 0; index < REACH_MAX_DESKTOP_WIDGETS; ++index)
    {
        if (bounds_changed || !reach_rect_equal(arranged[index], widgets->cards[index]))
            widgets->snaps[index] = {};
    }
    std::memcpy(widgets->cards, arranged, sizeof(arranged));
    reach_widgets_publish_cards(widgets);
    return changed || bounds_changed;
}

static void reach_widgets_rect(reach_render_command_buffer *commands, reach_rect_f32 rect,
                               float radius, reach_color color)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_RECT;
    command.rect = rect;
    command.radius = radius;
    command.color = color;
    (void)reach_render_command_buffer_push(commands, &command);
}

static void reach_widgets_text(reach_render_command_buffer *commands, reach_rect_f32 rect,
                               const uint16_t *value, float size, int32_t weight, reach_color color,
                               int32_t alignment = REACH_TEXT_ALIGNMENT_LEADING)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_TEXT;
    command.rect = rect;
    command.text_size = size;
    command.text_weight = weight;
    command.text_alignment = alignment;
    command.text_ellipsis = 1;
    command.color = color;
    (void)reach_copy_utf16(command.text, 260, value);
    (void)reach_render_command_buffer_push(commands, &command);
}

static void reach_widgets_card(reach_render_command_buffer *commands, const reach_theme *theme,
                               reach_rect_f32 rect, float radius, float scale, reach_glass glass)
{
    float border = reach_border_thickness(scale);
    reach_render_command shape = {};
    shape.type = REACH_RENDER_COMMAND_RECT;
    shape.rect = rect;
    shape.radius = radius;
    shape.glass = glass;
    (void)reach_render_push_bordered_background(commands, &shape, theme->accent.surface,
                                                theme->border, border, &theme->shadow, scale);
}

static void reach_widgets_decorate(reach_render_command_buffer *commands, reach_rect_f32 inner,
                                   float radius, reach_color decoration, reach_color ribbon_color,
                                   reach_glass glass)
{
    reach_render_command tint = {};
    tint.type = REACH_RENDER_COMMAND_RECT;
    tint.rect = inner;
    tint.radius = radius;
    tint.color = decoration;
    tint.fill_gradient = REACH_RENDER_FILL_EASED_FADE_DOWN;
    tint.glass = glass;
    (void)reach_render_command_buffer_push(commands, &tint);

    const float span = inner.width * 1.38f;
    for (int32_t wave = 0; wave < 2; ++wave)
    {
        reach_render_command ribbon = {};
        ribbon.type = REACH_RENDER_COMMAND_CLIPPED_ROUNDED_RECT;
        ribbon.rect = {inner.x + inner.width * (wave == 0 ? -0.55f : 0.16f),
                       inner.y + inner.height * (wave == 0 ? 0.64f : 0.76f), span, span};
        ribbon.radius = span * 0.5f;
        ribbon.color = ribbon_color;
        ribbon.clip_rect = inner;
        ribbon.clip_radius = radius;
        ribbon.glass = glass;
        (void)reach_render_command_buffer_push(commands, &ribbon);
    }
}

static void reach_widgets_format_speed(uint16_t (&clock)[24], uint32_t speed, bool memory)
{
    if (speed == 0)
    {
        (void)reach_copy_utf16(clock, std::size(clock), (const uint16_t *)u"—");
    }
    else if (memory)
    {
        (void)reach_format_utf16(clock, std::size(clock), "%u MT/s", speed);
    }
    else if (speed >= 1000)
    {
        (void)reach_format_utf16(clock, std::size(clock), "%.2f GHz", speed / 1000.0);
    }
    else
    {
        (void)reach_format_utf16(clock, std::size(clock), "%u MHz", speed);
    }
}

static void reach_widgets_segments(reach_render_command_buffer *commands, const reach_theme *theme,
                                   reach_rect_f32 track, float value, float scale, bool available)
{
    const float gap = 3.0f * scale;
    const float pill_width = 8.0f * scale;
    const float height = std::min(10.0f * scale, track.height);
    const int32_t segments = (int32_t)((track.width + gap) / (pill_width + gap));
    if (segments == 0)
    {
        return;
    }

    const float meter_width = segments * (pill_width + gap) - gap;
    const float meter_x = track.x + track.width - meter_width;
    const float amount_filled =
        available ? std::clamp(value / 100.0f, 0.0f, 1.0f) * segments : 0.0f;
    const reach_color empty = theme->accent.text_tint;
    const reach_color muted = theme->accent.text_muted;
    for (int32_t segment = 0; segment < segments; ++segment)
    {
        const reach_rect_f32 pill = {meter_x + segment * (pill_width + gap),
                                     track.y + (track.height - height) * 0.5f, pill_width, height};
        const float position = segments > 1 ? (float)segment / (segments - 1) : 1.0f;
        const reach_color color = segment < amount_filled
                                      ? reach_theme_color_mix(muted, theme->accent.text, position)
                                      : empty;
        reach_widgets_rect(commands, pill, std::min(3.0f * scale, height * 0.5f), color);
    }
}

static void reach_widgets_meter(reach_render_command_buffer *commands, const reach_theme *theme,
                                reach_rect_f32 body, float y, const uint16_t *label, float value,
                                float scale, bool available, const uint16_t *detail,
                                float detail_width, bool show_labeled_percentage = true)
{
    uint16_t percentage[16] = {};
    if (available)
    {
        (void)reach_format_utf16(percentage, std::size(percentage), "%.0f%%", value);
    }
    else
    {
        (void)reach_copy_utf16(percentage, std::size(percentage), (const uint16_t *)u"—");
    }

    uint16_t labeled_percentage[24] = {};
    const uint16_t *left = label;
    const uint16_t *right = percentage;
    if (detail != nullptr)
    {
        if (show_labeled_percentage)
        {
            const size_t capacity = std::size(labeled_percentage);
            (void)reach_copy_utf16(labeled_percentage, capacity, label);
            (void)reach_append_utf16(labeled_percentage, capacity, (const uint16_t *)u"  ");
            (void)reach_append_utf16(labeled_percentage, capacity, percentage);
            left = labeled_percentage;
        }
        right = detail;
    }

    const float inset = 2.0f * scale;
    const float label_width = 76.0f * scale;
    const float column_gap = 8.0f * scale;
    const float track_x = body.x + inset + label_width + column_gap;
    const float detail_x = body.x + body.width - inset - detail_width;
    reach_widgets_text(commands, {body.x + inset, y, label_width, 22.0f * scale},
                       reinterpret_cast<const uint16_t *>(left), REACH_TEXT_SIZE_SMALL * scale,
                       REACH_TEXT_WEIGHT_SEMIBOLD, theme->text.primary);
    reach_widgets_text(commands, {detail_x, y, detail_width, 22.0f * scale},
                       reinterpret_cast<const uint16_t *>(right), REACH_TEXT_SIZE_SMALL * scale,
                       REACH_TEXT_WEIGHT_SEMIBOLD, theme->text.primary,
                       REACH_TEXT_ALIGNMENT_TRAILING);
    const float track_width = std::max(0.0f, detail_x - column_gap - track_x);
    const reach_rect_f32 track = {track_x, y, track_width, 22.0f * scale};
    if (!available && detail != nullptr && !show_labeled_percentage)
    {
        reach_widgets_text(commands, track, (const uint16_t *)u"—", REACH_TEXT_SIZE_SMALL * scale,
                           REACH_TEXT_WEIGHT_SEMIBOLD, theme->text.secondary,
                           REACH_TEXT_ALIGNMENT_CENTER);
        return;
    }
    reach_widgets_segments(commands, theme, track, value, scale, available);
}

static void reach_widgets_title(reach_render_command_buffer *commands, const reach_theme *theme,
                                reach_rect_f32 bounds, const uint16_t *label, float scale,
                                int32_t alignment = REACH_TEXT_ALIGNMENT_LEADING,
                                float size = REACH_TEXT_SIZE_SMALL)
{
    reach_widgets_text(commands, bounds, label, size * scale, REACH_TEXT_WEIGHT_SEMIBOLD,
                       theme->text.primary, alignment);
}

static void reach_widgets_section_header(reach_render_command_buffer *commands,
                                         const reach_theme *theme, reach_rect_f32 section,
                                         const uint16_t *section_label, const uint16_t *badge_label,
                                         float badge_alpha, float scale,
                                         const reach_text_measure_port *text_measure)
{
    const float text_size = REACH_TEXT_SIZE_SMALL * scale;
    const float badge_padding = 9.0f * scale;
    const float badge_width =
        std::ceil(reach_text_width_or_estimate(text_measure, badge_label, text_size,
                                               REACH_TEXT_WEIGHT_SEMIBOLD, 0.65f)) +
        2.0f * badge_padding;
    const float badge_height = 22.0f * scale;
    const reach_rect_f32 badge = {section.x + section.width - badge_width - 2.0f * scale,
                                  section.y + (section.height - badge_height) * 0.5f, badge_width,
                                  badge_height};
    reach_widgets_rect(commands, badge, badge.height * 0.5f,
                       reach_theme_color_alpha(theme->accent.text, badge_alpha));
    reach_widgets_text(commands, badge, badge_label, text_size, REACH_TEXT_WEIGHT_SEMIBOLD,
                       theme->text.primary, REACH_TEXT_ALIGNMENT_CENTER);
    const float label_width =
        std::ceil(reach_text_width_or_estimate(text_measure, section_label, text_size,
                                               REACH_TEXT_WEIGHT_SEMIBOLD, 0.65f)) +
        scale;
    reach_widgets_text(commands, {section.x, section.y, label_width, section.height}, section_label,
                       text_size, REACH_TEXT_WEIGHT_SEMIBOLD, theme->text.primary);
    const float divider_x = section.x + label_width + 8.0f * scale;
    const float divider_width = badge.x - divider_x - 8.0f * scale;
    if (divider_width > 0.0f)
    {
        reach_widgets_rect(commands,
                           reach_ui_horizontal_separator_bounds(
                               divider_x, section.y + section.height * 0.5f, divider_width),
                           0.0f, theme->accent.text_tint);
    }
}

static void reach_widgets_format_rate(uint16_t (&text)[24], const char *arrow,
                                      uint64_t bytes_per_second, bool available)
{
    static const char *const units[] = {"KB/s", "MB/s", "GB/s"};
    if (!available)
    {
        (void)reach_format_utf16(text, std::size(text), "%s —", arrow);
        return;
    }
    double value = (double)bytes_per_second / 1024.0;
    size_t unit = 0;
    while (value >= 999.5 && unit + 1 < std::size(units))
    {
        value /= 1024.0;
        ++unit;
    }
    (void)reach_format_utf16(text, std::size(text), unit == 0 ? "%s %.0f %s" : "%s %.1f %s", arrow,
                             value, units[unit]);
}

static void reach_widgets_system_compact_render(reach_render_command_buffer *commands,
                                                const reach_theme *theme, reach_rect_f32 card,
                                                float scale,
                                                const reach_system_stats_snapshot &stats,
                                                const reach_text_measure_port *text_measure)
{
    struct meter_row
    {
        const uint16_t *label;
        float percent;
        bool available;
        uint16_t detail[24];
    };
    const bool dedicated = stats.dedicated_gpu_present != 0;
    const bool has_temperature =
        stats.gpu_temperature_available && std::isfinite(stats.gpu_temperature_c);
    meter_row rows[4] = {
        {(const uint16_t *)u"CPU", stats.cpu_percent, stats.valid != 0, {}},
        {(const uint16_t *)u"RAM", stats.memory_percent, stats.valid != 0, {}},
        {(const uint16_t *)u"GPU", stats.gpu_percent, stats.gpu_available != 0, {}},
        {(const uint16_t *)u"VRAM",
         stats.vram_percent,
         stats.vram_available != 0 && stats.gpu_integrated == 0,
         {}},
    };
    const size_t row_count = dedicated ? 4 : 3;
    reach_widgets_format_speed(rows[0].detail, stats.cpu_clock_mhz, false);
    reach_widgets_format_speed(rows[1].detail, stats.memory_speed_mt_s, true);
    const bool show_temperature = has_temperature && (dedicated || stats.gpu_clock_mhz == 0);
    if (show_temperature)
    {
        (void)reach_format_utf16(rows[2].detail, std::size(rows[2].detail), "%.0f°C",
                                 stats.gpu_temperature_c);
        reach_widgets_format_speed(rows[3].detail, stats.gpu_clock_mhz, false);
    }
    else
    {
        reach_widgets_format_speed(rows[2].detail, stats.gpu_clock_mhz, false);
    }

    const float text_size = REACH_TEXT_SIZE_SMALL * scale;
    const auto text_width = [&](const uint16_t *text, int32_t weight)
    {
        return std::ceil(
                   reach_text_width_or_estimate(text_measure, text, text_size, weight, 0.65f)) +
               scale;
    };
    const float inset = 16.0f * scale;
    const float gap = 10.0f * scale;
    const float left = card.x + inset;
    const float right = card.x + card.width - inset;
    const float label_width = text_width((const uint16_t *)u"VRAM", REACH_TEXT_WEIGHT_SEMIBOLD);
    const float percent_width = text_width((const uint16_t *)u"100%", REACH_TEXT_WEIGHT_SEMIBOLD);
    float detail_width = 0.0f;
    for (size_t index = 0; index < row_count; ++index)
    {
        detail_width =
            std::max(detail_width, text_width(rows[index].detail, REACH_TEXT_WEIGHT_NORMAL));
    }

    const float row_height = 22.0f * scale;
    const float margin = 14.0f * scale;
    const float row_step = (card.height - 2.0f * margin - row_height) / (float)row_count;
    float y = card.y + margin;
    for (size_t index = 0; index < row_count; ++index)
    {
        const auto &row = rows[index];
        uint16_t percent[16] = {};
        if (row.available)
        {
            (void)reach_format_utf16(percent, std::size(percent), "%.0f%%", row.percent);
        }
        else
        {
            (void)reach_copy_utf16(percent, std::size(percent), (const uint16_t *)u"—");
        }
        const float percent_x = left + label_width + gap;
        const float track_x = percent_x + percent_width + gap;
        const float detail_x = right - detail_width;
        reach_widgets_text(commands, {left, y, label_width, row_height}, row.label, text_size,
                           REACH_TEXT_WEIGHT_SEMIBOLD, theme->text.primary);
        reach_widgets_text(commands, {percent_x, y, percent_width, row_height}, percent, text_size,
                           REACH_TEXT_WEIGHT_SEMIBOLD, theme->text.primary,
                           REACH_TEXT_ALIGNMENT_TRAILING);
        reach_widgets_segments(commands, theme,
                               {track_x, y, std::max(0.0f, detail_x - gap - track_x), row_height},
                               row.percent, scale, row.available);
        reach_widgets_text(commands, {detail_x, y, detail_width, row_height}, row.detail, text_size,
                           REACH_TEXT_WEIGHT_NORMAL, theme->text.secondary,
                           REACH_TEXT_ALIGNMENT_TRAILING);
        y += row_step;
    }

    uint16_t download[24] = {};
    uint16_t upload[24] = {};
    reach_widgets_format_rate(download, "↓", stats.network_received_bytes_per_second,
                              stats.valid != 0);
    reach_widgets_format_rate(upload, "↑", stats.network_sent_bytes_per_second, stats.valid != 0);
    const float rate_width =
        text_width((const uint16_t *)u"↓ 999.9 MB/s", REACH_TEXT_WEIGHT_SEMIBOLD);
    reach_widgets_text(
        commands,
        {left, y, text_width((const uint16_t *)u"Network", REACH_TEXT_WEIGHT_SEMIBOLD), row_height},
        (const uint16_t *)u"Network", text_size, REACH_TEXT_WEIGHT_SEMIBOLD, theme->text.primary);
    reach_widgets_text(commands, {right - 2.0f * rate_width - gap, y, rate_width, row_height},
                       download, text_size, REACH_TEXT_WEIGHT_SEMIBOLD, theme->text.primary,
                       REACH_TEXT_ALIGNMENT_TRAILING);
    reach_widgets_text(commands, {right - rate_width, y, rate_width, row_height}, upload, text_size,
                       REACH_TEXT_WEIGHT_SEMIBOLD, theme->text.primary,
                       REACH_TEXT_ALIGNMENT_TRAILING);
}

static void reach_widgets_system_render(reach_render_command_buffer *commands,
                                        const reach_theme *theme, const reach_widget_chrome &chrome,
                                        float scale, const reach_system_stats_snapshot &stats,
                                        const reach_text_measure_port *text_measure)
{
    reach_widgets_title(commands, theme, chrome.header,
                        reach_widget_definition_at(REACH_WIDGET_SYSTEM)->label, scale);
    uint16_t speeds[3][24] = {};
    reach_widgets_format_speed(speeds[0], stats.cpu_clock_mhz, false);
    reach_widgets_format_speed(speeds[1], stats.memory_speed_mt_s, true);
    reach_widgets_format_speed(speeds[2], stats.gpu_clock_mhz, false);
    float clock_width = reach_text_width_or_estimate(text_measure, (const uint16_t *)u"100%",
                                                     REACH_TEXT_SIZE_SMALL * scale,
                                                     REACH_TEXT_WEIGHT_SEMIBOLD, 0.65f);
    for (const auto &speed : speeds)
    {
        clock_width = std::max(clock_width, reach_text_width_or_estimate(
                                                text_measure, speed, REACH_TEXT_SIZE_SMALL * scale,
                                                REACH_TEXT_WEIGHT_SEMIBOLD, 0.65f));
    }
    clock_width = std::ceil(clock_width) + scale;

    const float row_height = 22.0f * scale;
    const float before_section = 5.0f * scale;
    const float after_section = 4.0f * scale;
    const float row_gap = (chrome.body.height - row_height - before_section - after_section) / 5.0f;
    const float first_row = chrome.body.y;
    reach_widgets_meter(commands, theme, chrome.body, first_row, (const uint16_t *)u"CPU",
                        stats.cpu_percent, scale, stats.valid != 0, speeds[0], clock_width);
    reach_widgets_meter(commands, theme, chrome.body, first_row + row_gap, (const uint16_t *)u"RAM",
                        stats.memory_percent, scale, stats.valid != 0, speeds[1], clock_width);

    const reach_rect_f32 section = {chrome.body.x + 2.0f * scale,
                                    first_row + 2.0f * row_gap + before_section,
                                    chrome.body.width - 2.0f * scale, chrome.header.height};
    const bool has_temperature =
        stats.gpu_temperature_available && std::isfinite(stats.gpu_temperature_c);
    uint16_t temperature[24] = {};
    float thermal_tint = 0.08f;
    if (has_temperature)
    {
        (void)reach_format_utf16(temperature, std::size(temperature), "GPU temp  %.0f°C",
                                 stats.gpu_temperature_c);
        const float heat = std::clamp((stats.gpu_temperature_c - 40.0f) / 50.0f, 0.0f, 1.0f);
        thermal_tint = 0.14f + heat * 0.28f;
    }
    else
    {
        (void)reach_copy_utf16(temperature, std::size(temperature),
                               (const uint16_t *)u"GPU temp  —");
    }

    reach_widgets_section_header(commands, theme, section, (const uint16_t *)u"GPU monitor",
                                 temperature, thermal_tint, scale, text_measure);

    const float gpu_row = section.y + row_gap + after_section;
    reach_widgets_meter(commands, theme, chrome.body, gpu_row, (const uint16_t *)u"GPU",
                        stats.gpu_percent, scale, stats.gpu_available != 0, nullptr, clock_width);
    const float clock_row = gpu_row + row_gap;
    const bool clock_range_available = stats.gpu_clock_mhz != 0 && stats.gpu_clock_max_mhz != 0;
    const float clock_percent =
        clock_range_available ? 100.0f * (float)stats.gpu_clock_mhz / (float)stats.gpu_clock_max_mhz
                              : 0.0f;
    reach_widgets_meter(commands, theme, chrome.body, clock_row, (const uint16_t *)u"Clock speed",
                        clock_percent, scale, clock_range_available, speeds[2], clock_width, false);
    reach_widgets_meter(commands, theme, chrome.body, clock_row + row_gap,
                        (const uint16_t *)u"VRAM", stats.vram_percent, scale,
                        stats.vram_available != 0, nullptr, clock_width);
}

static const char16_t *const reach_widgets_months[12] = {
    u"January", u"February", u"March",     u"April",   u"May",      u"June",
    u"July",    u"August",   u"September", u"October", u"November", u"December"};

static int32_t reach_widgets_days_in_month(int32_t year, int32_t month)
{
    static const int32_t days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int32_t count = days[month - 1];
    if (month == 2 && (year % 400 == 0 || (year % 4 == 0 && year % 100 != 0)))
    {
        ++count;
    }
    return count;
}

static int32_t reach_widgets_month_weekday(int32_t year, int32_t month)
{
    static const int32_t offsets[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (month < 3)
    {
        --year;
    }
    return (year + year / 4 - year / 100 + year / 400 + offsets[month - 1] + 1) % 7;
}

static void reach_widgets_resize_grip(reach_render_command_buffer *commands,
                                      const reach_theme *theme, reach_rect_f32 grip, float scale)
{
    reach_widgets_rect(commands,
                       {grip.x + 4.0f * scale, grip.y + 10.0f * scale, 11.0f * scale, 2.0f * scale},
                       scale, theme->text.tertiary);
}

static void reach_widgets_footer_button(reach_render_command_buffer *commands,
                                        const reach_theme *theme, reach_rect_f32 bounds,
                                        const char16_t *label, float scale)
{
    reach_widgets_rect(commands, bounds, widget_control_radius_dp * scale, theme->accent.tint);
    reach_widgets_title(commands, theme, bounds, reinterpret_cast<const uint16_t *>(label), scale,
                        REACH_TEXT_ALIGNMENT_CENTER);
}

static void reach_widgets_pomodoro_render(const reach_widgets *widgets, const reach_theme *theme,
                                          const reach_widget_chrome &chrome, reach_widget_size size,
                                          float scale, reach_render_command_buffer *commands)
{
    const bool large = size == REACH_WIDGET_SIZE_LARGE;
    uint16_t buffer[260] = {};
    const char16_t *phase = widgets->pomodoro.phase == 0   ? u"Focus"
                            : widgets->pomodoro.phase == 1 ? u"Short break"
                                                           : u"Long break";
    const auto *label = reach_widget_definition_at(REACH_WIDGET_POMODORO)->label;
    (void)reach_copy_utf16(buffer, std::size(buffer), label);
    (void)reach_append_utf16(buffer, std::size(buffer), (const uint16_t *)u" · ");
    (void)reach_append_utf16(buffer, std::size(buffer), reinterpret_cast<const uint16_t *>(phase));
    reach_widgets_title(commands, theme, chrome.header, buffer, scale);
    uint64_t seconds = (uint64_t)std::ceil(
        reach_pomodoro_remaining(widgets->pomodoro, reach_motion_now_seconds()));
    (void)reach_format_utf16(buffer, std::size(buffer), "%02llu:%02llu",
                             (unsigned long long)(seconds / 60),
                             (unsigned long long)(seconds % 60));
    reach_widgets_text(
        commands, {chrome.body.x, chrome.body.y + 5.0f * scale, chrome.body.width, 43.0f * scale},
        buffer, REACH_TEXT_SIZE_XLARGE * scale, REACH_TEXT_WEIGHT_DEMIBOLD, theme->text.primary,
        REACH_TEXT_ALIGNMENT_CENTER);
    const char *session = "Session %d";
    if (widgets->pomodoro.phase != 0)
    {
        session = large ? "Next focus session %d" : "Next: session %d";
    }
    else if (widgets->pomodoro_completed)
    {
        session = large ? "Break complete · session %d ready" : "Session %d ready";
    }
    (void)reach_format_utf16(buffer, std::size(buffer), session, widgets->pomodoro.completed + 1);
    const reach_rect_f32 session_bounds =
        large ? reach_rect_f32{chrome.body.x, chrome.body.y + 50.0f * scale, chrome.body.width,
                               18.0f * scale}
              : chrome.header;
    reach_widgets_text(commands, session_bounds, buffer, REACH_TEXT_SIZE_XSMALL * scale,
                       REACH_TEXT_WEIGHT_NORMAL, theme->text.primary,
                       large ? REACH_TEXT_ALIGNMENT_CENTER : REACH_TEXT_ALIGNMENT_TRAILING);
    float duration = widgets->pomodoro.phase == 0   ? 1500.0f
                     : widgets->pomodoro.phase == 1 ? 300.0f
                                                    : 900.0f;
    const reach_rect_f32 track = {chrome.footer.x, chrome.footer.y - 9.0f * scale,
                                  chrome.footer.width, 4.0f * scale};
    const float progress =
        100.0f *
        (1.0f -
         (float)reach_pomodoro_remaining(widgets->pomodoro, reach_motion_now_seconds()) / duration);
    reach_widgets_segments(commands, theme, track, progress, scale, true);
    const char16_t *const labels[] = {widgets->pomodoro.running ? u"Pause" : u"Start", u"Skip",
                                      u"Reset"};
    const auto &controls = reach_widgets_controls[REACH_WIDGET_POMODORO];
    for (int32_t button = 0; button < controls.count; ++button)
    {
        const auto bounds = reach_widgets_control_bounds(chrome, controls, button, scale);
        reach_widgets_footer_button(commands, theme, bounds, labels[button], scale);
    }
}

static void reach_widgets_now_playing_render(const reach_widgets *widgets, const reach_theme *theme,
                                             reach_rect_f32 card, reach_widget_size size,
                                             float scale, reach_render_command_buffer *commands)
{
    const auto &media = widgets->media_snapshot;
    const bool small = size == REACH_WIDGET_SIZE_SMALL;
    if (!media.has_session)
    {
        reach_widgets_text(commands, card, (const uint16_t *)u"Nothing playing",
                           (small ? REACH_TEXT_SIZE_SMALL : REACH_TEXT_SIZE_LARGE) * scale,
                           REACH_TEXT_WEIGHT_DEMIBOLD, theme->text.primary,
                           REACH_TEXT_ALIGNMENT_CENTER);
        return;
    }
    const auto layout = reach_widgets_media_layout(card, size, media, scale);
    if (media.cover_image_id != 0)
    {
        const float card_radius = REACH_RADIUS_LARGE * scale;
        const float radius_min = REACH_RADIUS_MIN * scale;
        reach_render_command cover = {};
        cover.type = REACH_RENDER_COMMAND_ICON;
        cover.rect = layout.cover;
        cover.icon_id = media.cover_image_id;
        cover.icon_crop_to_fill = 1;
        cover.radius = reach_nested_radius(card_radius, layout.cover.x - card.x, radius_min);
        cover.corner_mask = REACH_RENDER_CORNER_ALL;
        cover.color.a = 1.0f;
        if (layout.cover_fills_top)
        {
            const auto inner = reach_border_content_rect(scale, card);
            cover.rect = {inner.x, inner.y, inner.width, layout.cover.height - inner.y};
            cover.radius = reach_nested_radius(card_radius, inner.x - card.x, radius_min);
            cover.corner_mask = REACH_RENDER_CORNER_TOP_LEFT | REACH_RENDER_CORNER_TOP_RIGHT;
            cover.icon_fade_down_start = 0.3f;
        }
        (void)reach_render_command_buffer_push(commands, &cover);
    }
    if (!small)
    {
        reach_widgets_text(commands, layout.title, media.title, REACH_TEXT_SIZE_MEDIUM * scale,
                           REACH_TEXT_WEIGHT_DEMIBOLD, theme->text.primary);
        reach_widgets_text(commands, layout.artist, media.artist, REACH_TEXT_SIZE_SMALL * scale,
                           REACH_TEXT_WEIGHT_NORMAL, theme->text.primary);
    }
    if (layout.album.width > 0.0f)
    {
        reach_widgets_text(commands, layout.album, media.album, REACH_TEXT_SIZE_SMALL * scale,
                           REACH_TEXT_WEIGHT_NORMAL, theme->text.primary);
    }
    if (layout.duration.width > 0.0f)
    {
        const int32_t total = (int32_t)std::lround(media.timeline.duration_seconds);
        uint16_t text[16] = {};
        if (total >= 3600)
            (void)reach_format_utf16(text, std::size(text), "%d:%02d:%02d", total / 3600,
                                     total / 60 % 60, total % 60);
        else
            (void)reach_format_utf16(text, std::size(text), "%d:%02d", total / 60, total % 60);
        reach_widgets_text(commands, layout.duration, text, REACH_TEXT_SIZE_XSMALL * scale,
                           REACH_TEXT_WEIGHT_NORMAL, theme->text.primary,
                           REACH_TEXT_ALIGNMENT_TRAILING);
    }
    const reach_vector_icon_id icons[3] = {REACH_VECTOR_ICON_PREVIOUS,
                                           media.playback == REACH_MEDIA_PLAYBACK_PLAYING
                                               ? REACH_VECTOR_ICON_PAUSE
                                               : REACH_VECTOR_ICON_PLAY,
                                           REACH_VECTOR_ICON_NEXT};
    const int32_t enabled[3] = {media.previous_enabled, media.play_pause_enabled,
                                media.next_enabled};
    for (int32_t control = 0; control < 3; ++control)
    {
        const auto &button = layout.buttons[control];
        const bool play = control == 1;
        if (play && !small)
        {
            reach_widgets_rect(commands, button, button.height * 0.5f,
                               enabled[control] ? theme->accent.tint : theme->fill.tertiary);
        }
        const float extent = (play ? 18.0f : 16.0f) * scale;
        reach_render_command icon = {};
        icon.type = REACH_RENDER_COMMAND_VECTOR_ICON;
        icon.icon_id = icons[control];
        icon.rect = {button.x + (button.width - extent) * 0.5f,
                     button.y + (button.height - extent) * 0.5f, extent, extent};
        icon.color = enabled[control] ? theme->text.primary : theme->text.tertiary;
        (void)reach_render_command_buffer_push(commands, &icon);
    }
}

static void reach_widgets_render_body(const reach_widgets *widgets, size_t index,
                                      reach_rect_f32 card, reach_widget_size size,
                                      const reach_widget_chrome &chrome, const reach_theme *actual,
                                      float scale, const reach_text_measure_port *text_measure,
                                      reach_render_command_buffer *commands)
{
    if (index == REACH_WIDGET_POMODORO)
    {
        reach_widgets_pomodoro_render(widgets, actual, chrome, size, scale, commands);
        return;
    }
    if (index == REACH_WIDGET_NOW_PLAYING)
    {
        reach_widgets_now_playing_render(widgets, actual, card, size, scale, commands);
        return;
    }
    const auto &title = chrome.header;
    const auto &body = chrome.body;
    reach_rect_f32 value = {body.x, body.y + 4.0f * scale, body.width, 42.0f * scale};
    uint16_t buffer[128] = {};
    if (index == REACH_WIDGET_CLOCK)
    {
        reach_widgets_title(commands, actual, title, reach_widget_definition_at(index)->label,
                            scale);
        if (widgets->clock_snapshot.valid)
        {
            (void)reach_format_utf16(buffer, std::size(buffer), "%02d:%02d",
                                     widgets->clock_snapshot.hour, widgets->clock_snapshot.minute);
        }
        else
        {
            (void)reach_copy_utf16(buffer, std::size(buffer),
                                   (const uint16_t *)u"Time unavailable");
        }
    }
    else if (index == REACH_WIDGET_SYSTEM)
    {
        if (size == REACH_WIDGET_SIZE_MEDIUM)
        {
            reach_widgets_system_compact_render(commands, actual, card, scale,
                                                widgets->stats_snapshot, text_measure);
            return;
        }
        reach_widgets_system_render(commands, actual, chrome, scale, widgets->stats_snapshot,
                                    text_measure);
        return;
    }
    else if (index == REACH_WIDGET_STOPWATCH)
    {
        reach_widgets_title(commands, actual, title, reach_widget_definition_at(index)->label,
                            scale);
        double seconds =
            widgets->stopwatch_elapsed +
            (widgets->stopwatch_running ? reach_motion_now_seconds() - widgets->stopwatch_started
                                        : 0.0);
        uint64_t tenths = (uint64_t)(std::max(0.0, seconds) * 10.0);
        (void)reach_format_utf16(
            buffer, std::size(buffer), "%02llu:%02llu.%llu", (unsigned long long)(tenths / 600),
            (unsigned long long)(tenths / 10 % 60), (unsigned long long)(tenths % 10));
        reach_widgets_text(commands, value, buffer, REACH_TEXT_SIZE_XLARGE * scale,
                           REACH_TEXT_WEIGHT_DEMIBOLD, actual->text.primary,
                           REACH_TEXT_ALIGNMENT_CENTER);
        const auto &controls = reach_widgets_controls[index];
        for (int32_t button = 0; button < controls.count; ++button)
        {
            const auto bounds = reach_widgets_control_bounds(chrome, controls, button, scale);
            const char16_t *label =
                button == 1 ? u"Reset" : (widgets->stopwatch_running ? u"Pause" : u"Start");
            reach_widgets_footer_button(commands, actual, bounds, label, scale);
        }
        return;
    }
    else if (index == REACH_WIDGET_CALENDAR)
    {
        if (!widgets->clock_snapshot.valid)
        {
            reach_widgets_title(commands, actual, title, reach_widget_definition_at(index)->label,
                                scale);
            reach_widgets_text(commands, body, (const uint16_t *)u"Date unavailable",
                               REACH_TEXT_SIZE_MEDIUM * scale, REACH_TEXT_WEIGHT_NORMAL,
                               actual->text.primary, REACH_TEXT_ALIGNMENT_CENTER);
            return;
        }
        int32_t year = widgets->clock_snapshot.year;
        int32_t month = widgets->clock_snapshot.month;
        int32_t shifted = (year * 12 + month - 1) + widgets->calendar_month_offset;
        year = shifted / 12;
        month = shifted % 12 + 1;
        const uint16_t *month_label =
            reinterpret_cast<const uint16_t *>(reach_widgets_months[month - 1]);
        const bool compact = reach_widgets_compact_calendar((int32_t)index, size);
        const float month_size =
            (compact ? REACH_TEXT_SIZE_SMALL : REACH_TEXT_SIZE_HEADING) * scale;
        const float weekday_top = (compact ? 0.0f : 3.0f) * scale;
        const float weekday_height = (compact ? 14.0f : 22.0f) * scale;
        const float grid_top = (compact ? 14.0f : 29.0f) * scale;
        const float arrows_span = (compact ? 44.0f : 48.0f) * scale;
        const float header_avail = std::max(0.0f, title.width - arrows_span);
        const float month_width =
            std::min(header_avail,
                     std::ceil(reach_text_width_or_estimate(text_measure, month_label, month_size,
                                                            REACH_TEXT_WEIGHT_SEMIBOLD, 0.55f)));
        reach_widgets_text(commands, {title.x, title.y, month_width, title.height}, month_label,
                           month_size, REACH_TEXT_WEIGHT_SEMIBOLD, actual->text.primary,
                           REACH_TEXT_ALIGNMENT_LEADING);
        const float year_x = title.x + month_width + (compact ? 4.0f : 8.0f) * scale;
        const float year_width = std::max(0.0f, title.x + header_avail - year_x);
        if (year_width > 0.0f)
        {
            (void)reach_format_utf16(buffer, std::size(buffer), "%d", year);
            reach_widgets_text(
                commands,
                {year_x, title.y + (compact ? 0.0f : 3.0f) * scale, year_width, title.height},
                buffer, (compact ? REACH_TEXT_SIZE_SMALL : REACH_TEXT_SIZE_MEDIUM) * scale,
                compact ? REACH_TEXT_WEIGHT_SEMIBOLD : REACH_TEXT_WEIGHT_NORMAL,
                actual->text.secondary, REACH_TEXT_ALIGNMENT_LEADING);
        }
        reach_widgets_text(
            commands, reach_widgets_control_bounds(chrome, reach_widgets_controls[index], 0, scale),
            reinterpret_cast<const uint16_t *>(u"‹"), REACH_TEXT_SIZE_LARGE * scale,
            REACH_TEXT_WEIGHT_SEMIBOLD, actual->text.tertiary, REACH_TEXT_ALIGNMENT_CENTER);
        reach_widgets_text(
            commands, reach_widgets_control_bounds(chrome, reach_widgets_controls[index], 1, scale),
            reinterpret_cast<const uint16_t *>(u"›"), REACH_TEXT_SIZE_LARGE * scale,
            REACH_TEXT_WEIGHT_SEMIBOLD, actual->text.tertiary, REACH_TEXT_ALIGNMENT_CENTER);
        const char16_t *weekdays[7] = {u"S", u"M", u"T", u"W", u"T", u"F", u"S"};
        float cell_width = body.width / 7.0f;
        float cell_height = (body.height - grid_top) / 6.0f;
        int32_t first_weekday = reach_widgets_month_weekday(year, month);
        for (int32_t column = 0; column < 7; ++column)
        {
            const bool weekend = column == 0 || column == 6;
            reach_rect_f32 cell = {body.x + column * cell_width, body.y + weekday_top, cell_width,
                                   weekday_height};
            reach_widgets_text(commands, cell, reinterpret_cast<const uint16_t *>(weekdays[column]),
                               REACH_TEXT_SIZE_XSMALL * scale, REACH_TEXT_WEIGHT_SEMIBOLD,
                               weekend ? actual->text.tertiary : actual->text.secondary,
                               REACH_TEXT_ALIGNMENT_CENTER);
        }
        int32_t days = reach_widgets_days_in_month(year, month);
        int32_t prev_year = month == 1 ? year - 1 : year;
        int32_t prev_month = month == 1 ? 12 : month - 1;
        int32_t prev_days = reach_widgets_days_in_month(prev_year, prev_month);
        const float today_diameter =
            std::max(0.0f, std::min(28.0f * scale, std::min(cell_height - 2.0f * scale,
                                                            cell_width - 2.0f * scale)));
        for (int32_t slot = 0; slot < 42; ++slot)
        {
            int32_t row = slot / 7;
            int32_t column = slot % 7;
            int32_t day_offset = slot - first_weekday + 1;
            const bool in_month = day_offset >= 1 && day_offset <= days;
            int32_t display_day =
                in_month ? day_offset
                         : (day_offset < 1 ? prev_days + day_offset : day_offset - days);
            const bool today = in_month && widgets->calendar_month_offset == 0 &&
                               day_offset == widgets->clock_snapshot.day;
            const bool weekend = column == 0 || column == 6;
            reach_rect_f32 cell = {body.x + column * cell_width,
                                   body.y + grid_top + row * cell_height, cell_width, cell_height};
            if (today && today_diameter > 0.0f)
            {
                reach_rect_f32 circle = {cell.x + (cell.width - today_diameter) * 0.5f,
                                         cell.y + (cell.height - today_diameter) * 0.5f,
                                         today_diameter, today_diameter};
                reach_widgets_rect(commands, circle, today_diameter * 0.5f, actual->accent.fill);
            }
            reach_color day_color =
                today ? actual->text.primary
                      : (!in_month ? actual->text.quaternary
                                   : (weekend ? actual->text.secondary : actual->text.primary));
            (void)reach_format_utf16(buffer, std::size(buffer), "%d", display_day);
            reach_widgets_text(commands, cell, buffer,
                               (compact ? REACH_TEXT_SIZE_XSMALL : REACH_TEXT_SIZE_MEDIUM) * scale,
                               today ? REACH_TEXT_WEIGHT_BOLD : REACH_TEXT_WEIGHT_NORMAL, day_color,
                               REACH_TEXT_ALIGNMENT_CENTER);
        }
        return;
    }
    reach_widgets_text(commands, value, buffer,
                       (size == REACH_WIDGET_SIZE_SMALL && !widgets->clock_snapshot.valid
                            ? REACH_TEXT_SIZE_SMALL
                            : REACH_TEXT_SIZE_XLARGE) *
                           scale,
                       REACH_TEXT_WEIGHT_DEMIBOLD, actual->text.primary);
    if (index == REACH_WIDGET_CLOCK && widgets->clock_snapshot.valid)
    {
        (void)reach_format_utf16(buffer, std::size(buffer), "%04d / %02d / %02d",
                                 widgets->clock_snapshot.year, widgets->clock_snapshot.month,
                                 widgets->clock_snapshot.day);
        reach_widgets_text(commands, {body.x, body.y + 55.0f * scale, body.width, 24.0f * scale},
                           buffer, REACH_TEXT_SIZE_SMALL * scale, REACH_TEXT_WEIGHT_NORMAL,
                           actual->text.primary);
    }
}

static reach_point_f32 reach_widgets_polar(reach_point_f32 center, float radius, double degrees)
{
    const double radians = degrees * 3.14159265358979323846 / 180.0;
    return {center.x + radius * (float)std::sin(radians),
            center.y - radius * (float)std::cos(radians)};
}

static void reach_widgets_stroke(reach_render_command_buffer *commands, reach_point_f32 from,
                                 reach_point_f32 to, float width, reach_color color)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_LINE;
    command.rect = {from.x, from.y, to.x - from.x, to.y - from.y};
    command.stroke_width = width;
    command.stroke_cap = REACH_RENDER_STROKE_CAP_ROUND;
    command.color = color;
    (void)reach_render_command_buffer_push(commands, &command);
}

static void reach_widgets_dot(reach_render_command_buffer *commands, reach_point_f32 center,
                              float radius, reach_color color)
{
    reach_widgets_rect(commands,
                       {center.x - radius, center.y - radius, radius * 2.0f, radius * 2.0f}, radius,
                       color);
}

static float reach_widgets_face_unit(reach_rect_f32 card)
{
    return std::min(card.width, card.height) * 0.5f * reach_widgets_face_ratio / 70.0f;
}

static bool reach_widgets_square_face(size_t index)
{
    return index == REACH_WIDGET_SQUARE_TIME;
}

static float reach_widgets_square_edge(reach_rect_f32 card, float card_radius, float radius_min,
                                       float unit, double degrees)
{
    const float gap = 7.0f * unit;
    const double half_x = card.width * 0.5 - gap;
    const double half_y = card.height * 0.5 - gap;
    const double corner = reach_nested_radius(card_radius, gap, radius_min);
    const double radians = degrees * 3.14159265358979323846 / 180.0;
    const double x = std::fabs(std::sin(radians));
    const double y = std::fabs(std::cos(radians));
    const double side = std::min(x > 0.0 ? half_x / x : HUGE_VAL, y > 0.0 ? half_y / y : HUGE_VAL);
    const double corner_x = half_x - corner;
    const double corner_y = half_y - corner;
    if (x * side <= corner_x || y * side <= corner_y)
        return (float)side;
    const double along = x * corner_x + y * corner_y;
    return (float)(along + std::sqrt(along * along - (corner_x * corner_x + corner_y * corner_y -
                                                      corner * corner)));
}

static void reach_widgets_analog_face(const reach_widgets *widgets, const reach_theme *theme,
                                      size_t index, reach_rect_f32 card, float card_radius,
                                      reach_render_command_buffer *commands)
{
    const reach_point_f32 center = {card.width * 0.5f, card.height * 0.5f};
    const float unit = reach_widgets_face_unit(card);
    const bool square = reach_widgets_square_face(index);
    for (int32_t mark = 0; mark < 60; ++mark)
    {
        const bool hour = mark % 5 == 0;
        const double degrees = mark * 6.0;
        const float outer =
            square ? reach_widgets_square_edge(card, card_radius,
                                               REACH_RADIUS_MIN * widgets->dpi_scale, unit, degrees)
                   : 70.0f * unit;
        const float inner = square ? (hour ? 58.0f * unit : outer - 8.0f * unit) : 65.0f * unit;
        reach_widgets_stroke(commands, reach_widgets_polar(center, inner, degrees),
                             reach_widgets_polar(center, outer, degrees),
                             (hour ? 2.4f : 1.6f) * unit,
                             hour ? theme->text.primary : theme->border);
    }
    for (int32_t hour = 1; hour <= 12; ++hour)
    {
        if (square && hour % 3 != 0)
            continue;
        const reach_point_f32 at =
            reach_widgets_polar(center, (square ? 47.0f : 55.0f) * unit, hour * 30.0);
        uint16_t numeral[4] = {};
        (void)reach_format_utf16(numeral, std::size(numeral), "%d", hour);
        reach_widgets_text(commands,
                           {at.x - 14.0f * unit, at.y - 10.0f * unit, 28.0f * unit, 20.0f * unit},
                           numeral, REACH_TEXT_SIZE_LARGE * unit, REACH_TEXT_WEIGHT_SEMIBOLD,
                           theme->text.primary, REACH_TEXT_ALIGNMENT_CENTER);
    }
    if (!widgets->clock_snapshot.valid)
        return;
    static const char16_t *weekdays[7] = {u"SUN", u"MON", u"TUE", u"WED", u"THU", u"FRI", u"SAT"};
    const int32_t weekday = widgets->clock_snapshot.weekday;
    if (weekday >= 0 && weekday < 7)
        reach_widgets_text(
            commands,
            {center.x - 40.0f * unit, center.y - 34.0f * unit, 80.0f * unit, 16.0f * unit},
            reinterpret_cast<const uint16_t *>(weekdays[weekday]), REACH_TEXT_SIZE_XSMALL * unit,
            REACH_TEXT_WEIGHT_SEMIBOLD, theme->text.secondary, REACH_TEXT_ALIGNMENT_CENTER);
    const reach_rect_f32 window = {center.x + (square ? 4.0f : 12.0f) * unit,
                                   center.y - 9.0f * unit, 30.0f * unit, 18.0f * unit};
    reach_widgets_rect(commands, window, 6.0f * unit, theme->accent.tint);
    uint16_t day[4] = {};
    (void)reach_format_utf16(day, std::size(day), "%d", widgets->clock_snapshot.day);
    reach_widgets_text(commands, window, day, REACH_TEXT_SIZE_SMALL * unit,
                       REACH_TEXT_WEIGHT_SEMIBOLD, theme->text.primary,
                       REACH_TEXT_ALIGNMENT_CENTER);
}

static reach_result reach_widgets_push_shadow_caster(reach_render_command_buffer *commands,
                                                     uint64_t caster_id, uint64_t parent_id,
                                                     reach_rect_f32 bounds,
                                                     const reach_shadow &shadow, float scale)
{
    const reach_shadow_pad pad = reach_theme_shadow_pad(&shadow, scale);
    reach_render_group caster = {};
    caster.id = caster_id;
    caster.parent_id = parent_id;
    caster.bounds = {-pad.left, -pad.top, std::ceil(bounds.width) + pad.left + pad.right,
                     std::ceil(bounds.height) + pad.top + pad.bottom};
    reach_motion_set(&caster.x, std::round(bounds.x));
    reach_motion_set(&caster.y, std::round(bounds.y));
    caster.has_shadow = 1;
    caster.shadow = shadow;
    caster.shadow.offset_x *= scale;
    caster.shadow.offset_y *= scale;
    caster.shadow.blur *= scale;
    reach_result result = reach_render_command_buffer_begin_group(commands, &caster);
    reach_render_command_buffer_end_group(commands);
    return result;
}

static reach_result reach_widgets_media_small_text(const reach_widgets *widgets,
                                                   const reach_theme *theme, uint64_t card_group,
                                                   reach_rect_f32 card, reach_widget_size size,
                                                   float scale,
                                                   reach_render_command_buffer *commands)
{
    const auto &media = widgets->media_snapshot;
    if (size != REACH_WIDGET_SIZE_SMALL || !media.has_session)
        return REACH_OK;
    const auto layout = reach_widgets_media_layout(card, size, media, scale);
    const float left = std::min(layout.title.x, layout.artist.x);
    const float top = std::min(layout.title.y, layout.artist.y);
    const float right =
        std::max(layout.title.x + layout.title.width, layout.artist.x + layout.artist.width);
    const float bottom =
        std::max(layout.title.y + layout.title.height, layout.artist.y + layout.artist.height);
    const reach_rect_f32 bounds = {left, top, right - left, bottom - top};
    const reach_rect_f32 title_local = {layout.title.x - std::round(left),
                                        layout.title.y - std::round(top), layout.title.width,
                                        layout.title.height};
    const reach_rect_f32 artist_local = {layout.artist.x - std::round(left),
                                         layout.artist.y - std::round(top), layout.artist.width,
                                         layout.artist.height};
    reach_result result =
        reach_widgets_push_shadow_caster(commands, reach_widgets_media_text_group_base, card_group,
                                         bounds, theme->top_bar_text_shadow, scale);
    if (result != REACH_OK)
        return result;
    reach_render_group source = {};
    source.id = reach_widgets_media_text_group_base + 1;
    source.parent_id = reach_widgets_media_text_group_base;
    source.bounds = {0.0f, 0.0f, std::ceil(bounds.width), std::ceil(bounds.height)};
    result = reach_render_command_buffer_begin_group(commands, &source);
    if (result != REACH_OK)
        return result;
    reach_widgets_text(commands, title_local, media.title, REACH_TEXT_SIZE_MEDIUM * scale,
                       REACH_TEXT_WEIGHT_DEMIBOLD, theme->text.primary);
    reach_widgets_text(commands, artist_local, media.artist, REACH_TEXT_SIZE_SMALL * scale,
                       REACH_TEXT_WEIGHT_NORMAL, theme->text.primary);
    reach_render_command_buffer_end_group(commands);

    reach_render_group visible = {};
    visible.id = reach_widgets_media_text_group_base + 2;
    visible.parent_id = card_group;
    visible.bounds = source.bounds;
    reach_motion_set(&visible.x, std::round(bounds.x));
    reach_motion_set(&visible.y, std::round(bounds.y));
    result = reach_render_command_buffer_begin_group(commands, &visible);
    if (result != REACH_OK)
        return result;
    reach_widgets_text(commands, title_local, media.title, REACH_TEXT_SIZE_MEDIUM * scale,
                       REACH_TEXT_WEIGHT_DEMIBOLD, theme->text.primary);
    reach_widgets_text(commands, artist_local, media.artist, REACH_TEXT_SIZE_SMALL * scale,
                       REACH_TEXT_WEIGHT_NORMAL, theme->text.primary);
    reach_render_command_buffer_end_group(commands);
    return REACH_OK;
}

static reach_result reach_widgets_media_source_icon(const reach_widgets *widgets,
                                                    const reach_theme *theme, uint64_t card_group,
                                                    reach_rect_f32 card, reach_widget_size size,
                                                    float scale,
                                                    reach_render_command_buffer *commands)
{
    const auto &media = widgets->media_snapshot;
    if (!media.has_session || widgets->icons == nullptr || media.icon_ref[0] == 0)
        return REACH_OK;
    const uint64_t icon_id = reach_icon_service_lookup_monochrome(
        widgets->icons, media.icon_ref, reach_widgets_source_icon_size_px(scale));
    if (icon_id == 0)
        return REACH_OK;
    const auto bounds = reach_widgets_media_layout(card, size, media, scale).source_icon;

    reach_render_command icon = {};
    icon.type = REACH_RENDER_COMMAND_ICON;
    icon.rect = {0.0f, 0.0f, bounds.width, bounds.height};
    icon.icon_id = icon_id;
    icon.color.a = 1.0f;
    reach_render_group visible = {};
    visible.id = reach_widgets_source_icon_group_base;
    visible.parent_id = card_group;
    visible.bounds = {0.0f, 0.0f, std::ceil(bounds.width), std::ceil(bounds.height)};
    reach_motion_set(&visible.x, std::round(bounds.x));
    reach_motion_set(&visible.y, std::round(bounds.y));

    if (size == REACH_WIDGET_SIZE_SMALL)
    {
        reach_result result =
            reach_widgets_push_shadow_caster(commands, reach_widgets_source_icon_group_base + 1,
                                             card_group, bounds, theme->top_bar_text_shadow, scale);
        if (result != REACH_OK)
            return result;
        reach_render_group source = {};
        source.id = reach_widgets_source_icon_group_base + 2;
        source.parent_id = reach_widgets_source_icon_group_base + 1;
        source.bounds = visible.bounds;
        result = reach_render_command_buffer_begin_group(commands, &source);
        if (result != REACH_OK)
            return result;
        (void)reach_render_command_buffer_push(commands, &icon);
        reach_render_command_buffer_end_group(commands);
    }

    reach_result result = reach_render_command_buffer_begin_group(commands, &visible);
    if (result != REACH_OK)
        return result;
    icon.type = REACH_RENDER_COMMAND_ICON_TINT;
    icon.color = theme->text.primary;
    (void)reach_render_command_buffer_push(commands, &icon);
    reach_render_command_buffer_end_group(commands);
    return REACH_OK;
}

static reach_result reach_widgets_media_progress(const reach_widgets *widgets,
                                                 const reach_theme *theme, uint64_t card_group,
                                                 reach_rect_f32 card, reach_widget_size size,
                                                 float scale, reach_render_command_buffer *commands)
{
    const auto &media = widgets->media_snapshot;
    if (!media.has_session)
        return REACH_OK;
    const auto track = reach_render_pixel_aligned_rect(
        reach_widgets_media_layout(card, size, media, scale).progress);
    if (track.width <= 0.0f)
        return REACH_OK;
    const auto &timeline = media.timeline;
    const float radius = track.height * 0.5f;

    if (size == REACH_WIDGET_SIZE_SMALL)
    {
        reach_result shadow_result =
            reach_widgets_push_shadow_caster(commands, reach_widgets_progress_group_base + 2,
                                             card_group, track, theme->top_bar_text_shadow, scale);
        if (shadow_result != REACH_OK)
            return shadow_result;
        reach_render_group source = {};
        source.id = reach_widgets_progress_group_base + 3;
        source.parent_id = reach_widgets_progress_group_base + 2;
        source.bounds = {0.0f, 0.0f, std::ceil(track.width), std::ceil(track.height)};
        shadow_result = reach_render_command_buffer_begin_group(commands, &source);
        if (shadow_result != REACH_OK)
            return shadow_result;
        reach_widgets_rect(commands, {0.0f, 0.0f, track.width, track.height}, radius,
                           theme->text.primary);
        reach_render_command_buffer_end_group(commands);
    }

    reach_render_group bar = {};
    bar.id = reach_widgets_progress_group_base;
    bar.parent_id = card_group;
    bar.bounds = track;
    bar.clip = track;
    bar.has_clip = 1;
    bar.clip_radius = radius;
    bar.clip_uniform_radius = 1;
    reach_result result = reach_render_command_buffer_begin_group(commands, &bar);
    if (result != REACH_OK)
        return result;
    reach_widgets_rect(commands, track, radius, theme->fill.primary);
    reach_render_command_buffer_end_group(commands);

    reach_render_group fill = {};
    fill.id = reach_widgets_progress_group_base + 1;
    fill.parent_id = bar.id;
    fill.bounds = track;
    const float offset =
        (float)(timeline.position_seconds / timeline.duration_seconds - 1.0) * track.width;
    if (media.playback == REACH_MEDIA_PLAYBACK_PLAYING)
        reach_motion_start_at(&fill.x, offset, 0.0f,
                              (timeline.duration_seconds - timeline.position_seconds) /
                                  timeline.rate,
                              REACH_EASING_LINEAR, timeline.sampled_seconds);
    else
        reach_motion_set(&fill.x, offset);
    result = reach_render_command_buffer_begin_group(commands, &fill);
    if (result != REACH_OK)
        return result;
    reach_widgets_rect(commands, track, radius, theme->accent.text);
    reach_render_command_buffer_end_group(commands);
    return REACH_OK;
}

static reach_result reach_widgets_analog_hands(const reach_widgets *widgets,
                                               const reach_theme *theme, size_t index,
                                               uint64_t card_group, reach_rect_f32 card,
                                               reach_render_command_buffer *commands)
{
    const auto &clock = widgets->clock_snapshot;
    if (!clock.valid)
        return REACH_OK;
    const double now = widgets->analog_hand_epoch_seconds;
    const double seconds = widgets->analog_hand_clock_seconds;
    const reach_point_f32 center = {card.width * 0.5f, card.height * 0.5f};
    const float unit = reach_widgets_face_unit(card);
    const bool square = reach_widgets_square_face(index);
    struct hand
    {
        double degrees_per_second;
        double period_seconds;
        float length;
        float tail;
        float width;
        bool accent;
    };
    const hand hands[] = {
        {360.0 / 43200.0, 43200.0, square ? 38.0f : 34.0f, 0.0f, 7.0f, false},
        {360.0 / 3600.0, 3600.0, 66.0f, 0.0f, 4.0f, false},
        {360.0 / 60.0, 60.0, square ? 70.0f : 68.0f, 14.0f, 1.6f, true},
    };
    const uint64_t first_group = reach_widgets_hand_group_base + (square ? std::size(hands) : 0);
    for (size_t hand_index = 0; hand_index < std::size(hands); ++hand_index)
    {
        const hand &spec = hands[hand_index];
        const double degrees = std::fmod(seconds, spec.period_seconds) * spec.degrees_per_second;
        const reach_color color = spec.accent ? theme->accent.text : theme->text.primary;
        const float extent = (std::max(spec.length, 5.0f) + spec.width + 2.0f) * unit;
        reach_render_group group = {};
        group.id = first_group + hand_index;
        group.parent_id = card_group;
        group.bounds = {center.x - extent, center.y - extent, extent * 2.0f, extent * 2.0f};
        reach_motion_start_at(&group.rotation, 0.0f,
                              (float)(spec.degrees_per_second * reach_widgets_hand_travel_seconds),
                              reach_widgets_hand_travel_seconds, REACH_EASING_LINEAR, now);
        reach_result result = reach_render_command_buffer_begin_group(commands, &group);
        if (result != REACH_OK)
            return result;
        const reach_point_f32 tip = reach_widgets_polar(center, spec.length * unit, degrees);
        const reach_point_f32 tail = reach_widgets_polar(center, -spec.tail * unit, degrees);
        reach_widgets_stroke(commands, spec.tail > 0.0f ? tail : center, tip, spec.width * unit,
                             color);
        if (spec.tail > 0.0f)
        {
            reach_widgets_dot(commands, tail, 2.6f * unit, color);
            reach_widgets_dot(commands, center, 5.0f * unit, color);
        }
        reach_render_command_buffer_end_group(commands);
    }
    return REACH_OK;
}

static reach_result reach_widgets_begin_group(reach_render_command_buffer *commands, uint64_t id,
                                              reach_rect_f32 rect, reach_shadow_pad pad,
                                              const reach_motion &presence,
                                              const reach_widget_snap *snap = nullptr)
{
    reach_render_group group = {};
    group.id = id;
    group.opacity = presence;
    group.bounds = {-pad.left, -pad.top, std::ceil(rect.width) + pad.left + pad.right,
                    std::ceil(rect.height) + pad.top + pad.bottom};
    if (snap != nullptr && snap->x.generation != 0)
    {
        group.x = snap->x;
        group.y = snap->y;
    }
    else
    {
        reach_motion_set(&group.x, std::round(rect.x));
        reach_motion_set(&group.y, std::round(rect.y));
    }
    return reach_render_command_buffer_begin_group(commands, &group);
}

reach_result reach_widgets_render_desktop(const reach_widgets *widgets, const reach_theme *theme,
                                          float dpi_scale,
                                          const reach_text_measure_port *text_measure,
                                          reach_render_command_buffer *commands)
{
    if (widgets == nullptr || theme == nullptr || commands == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    float scale = dpi_scale > 0.0f ? dpi_scale : 1.0f;
    const float card_radius = REACH_RADIUS_LARGE * scale;
    const auto shadow_pad = reach_theme_shadow_pad(&theme->shadow, scale);
    constexpr uint64_t preview_group = reach_widgets_card_group_base + REACH_MAX_DESKTOP_WIDGETS;
    for (size_t draw = 0; draw < REACH_MAX_DESKTOP_WIDGETS; ++draw)
    {
        size_t index = draw;
        if (widgets->drag_index >= 0)
            index = draw + 1 < REACH_MAX_DESKTOP_WIDGETS
                        ? (draw < (size_t)widgets->drag_index ? draw : draw + 1)
                        : (size_t)widgets->drag_index;
        if ((widgets->enabled_mask & (1u << index)) == 0)
        {
            continue;
        }
        reach_rect_f32 rect = widgets->cards[index];
        if (rect.width <= 0 || rect.height <= 0)
            continue;
        if ((int32_t)index == widgets->drag_index && reach_widgets_preview_visible(widgets, rect))
        {
            const auto &target = widgets->drag_destination;
            reach_result result =
                reach_widgets_begin_group(commands, preview_group, target, {}, widgets->presence);
            if (result != REACH_OK)
            {
                return result;
            }
            reach_widgets_rect(commands, {0, 0, target.width, target.height}, card_radius,
                               theme->accent.selection);
            reach_render_command_buffer_end_group(commands);
        }
        reach_result result =
            reach_widgets_begin_group(commands, reach_widgets_card_group_base + index, rect,
                                      shadow_pad, widgets->presence, &widgets->snaps[index]);
        if (result != REACH_OK)
        {
            return result;
        }
        rect.x = 0;
        rect.y = 0;
        const reach_glass glass =
            (widgets->glass_mask & (1u << index)) != 0 ? theme->liquid_glass : reach_glass{};
        reach_widgets_card(commands, theme, rect, card_radius, scale, glass);
        const auto inner = reach_border_content_rect(scale, rect);
        const float inner_radius = reach_nested_radius(card_radius, reach_border_thickness(scale),
                                                       REACH_RADIUS_MIN * scale);
        const bool has_artwork =
            index == REACH_WIDGET_NOW_PLAYING && widgets->media_snapshot.cover_image_id != 0;
        reach_render_command_buffer_set_scissor(
            commands, {0, 0, std::ceil(rect.width), std::ceil(rect.height)});
        if (has_artwork)
        {
            reach_now_playing_artwork_render_input artwork = {};
            artwork.bounds = inner;
            artwork.radius = inner_radius;
            artwork.blur = REACH_NOW_PLAYING_ARTWORK_BLUR;
            artwork.cover_image_id = widgets->media_snapshot.cover_image_id;
            artwork.overlay = theme->widgets_artwork_overlay;
            artwork.glass =
                (widgets->glass_mask & (1u << index)) != 0 ? theme->glass : reach_glass{};
            (void)reach_now_playing_artwork_build_render_commands(&artwork, commands);
        }
        if ((widgets->glass_mask & (1u << index)) == 0)
        {
            reach_widgets_decorate(commands, inner, inner_radius, theme->accent.tint,
                                   theme->accent.faint, reach_glass{});
        }
        reach_render_command_buffer_clear_scissor(commands);
        const auto size = reach_widgets_layout_size(widgets, rect, scale);
        const auto chrome = reach_widgets_chrome_for((int32_t)index, size, rect, scale);
        const bool analog = index == REACH_WIDGET_ANALOG_TIME || index == REACH_WIDGET_SQUARE_TIME;
        if (analog)
            reach_widgets_analog_face(widgets, theme, index, rect, card_radius, commands);
        else
            reach_widgets_render_body(widgets, index, rect, size, chrome, theme, scale,
                                      text_measure, commands);
        const auto active = widgets->drag_index >= 0 ? widgets->drag_index : widgets->hovered_index;
        if ((int32_t)index == active && reach_widgets_resizable(widgets, index))
        {
            reach_widgets_resize_grip(commands, theme, chrome.resize, scale);
        }
        reach_render_command_buffer_end_group(commands);
        if (analog)
        {
            result = reach_widgets_analog_hands(
                widgets, theme, index, reach_widgets_card_group_base + index, rect, commands);
            if (result != REACH_OK)
                return result;
        }
        if (index == REACH_WIDGET_NOW_PLAYING)
        {
            result = reach_widgets_media_small_text(
                widgets, theme, reach_widgets_card_group_base + index, rect, size, scale, commands);
            if (result != REACH_OK)
                return result;
            result = reach_widgets_media_source_icon(
                widgets, theme, reach_widgets_card_group_base + index, rect, size, scale, commands);
            if (result != REACH_OK)
                return result;
            result = reach_widgets_media_progress(
                widgets, theme, reach_widgets_card_group_base + index, rect, size, scale, commands);
            if (result != REACH_OK)
                return result;
        }
    }
    return REACH_OK;
}
