#include "top_bar_now_playing.h"

#include <cstdio>
#include <memory>

static int failures = 0;

static void expect_true(bool condition, const char *message)
{
    if (!condition)
    {
        std::fprintf(stderr, "FAIL: %s\n", message);
        ++failures;
    }
}

static size_t count_commands(const reach_render_command_buffer &commands,
                             reach_render_command_type type)
{
    size_t count = 0;
    for (size_t index = 0; index < commands.count; ++index)
    {
        if (commands.commands[index].type == type)
        {
            ++count;
        }
    }
    return count;
}

static void test_playing_at_rest_and_hovered()
{
    reach_theme theme = *reach_theme_for_mode(REACH_THEME_MODE_DARK);
    reach_top_bar_now_playing_model model = {};
    model.visible = 1;
    model.playback = REACH_MEDIA_PLAYBACK_PLAYING;
    model.artist[0] = 'A';
    model.title[0] = 'T';
    model.play_pause_enabled = 1;

    reach_top_bar_now_playing_layout layout = {};
    layout.bounds = {0.0f, 6.0f, 180.0f, 21.4f};
    layout.cover = {7.0f, 9.7f, 14.0f, 14.0f};
    layout.text = {26.0f, 6.0f, 144.0f, 21.4f};
    layout.artist_width = 20.0f;
    layout.separator_width = 10.0f;
    layout.title_width = 20.0f;

    reach_top_bar_now_playing_render_input input = {};
    input.theme = &theme;
    input.model = &model;
    input.layout = &layout;
    input.dpi_scale = 1.0f;

    auto commands = std::make_unique<reach_render_command_buffer>();
    expect_true(reach_top_bar_now_playing_build_render_commands(&input, commands.get()) == REACH_OK,
                "playing at rest builds");
    expect_true(count_commands(*commands, REACH_RENDER_COMMAND_TEXT) == 3,
                "playing at rest emits artist, separator and title");
    expect_true(count_commands(*commands, REACH_RENDER_COMMAND_VECTOR_ICON) == 1,
                "playing at rest emits no media control glyphs");
    for (size_t index = 0; index < commands->group_count; ++index)
    {
        expect_true(!commands->groups[index].x.repeating, "playing emits no marquee animation");
    }

    layout.controls_visible = 1;
    layout.previous_button = {180.0f, 12.0f, 9.0f, 9.0f};
    layout.play_pause_button = {198.0f, 10.5f, 12.0f, 12.0f};
    layout.next_button = {220.0f, 12.0f, 9.0f, 9.0f};
    reach_render_command_buffer_clear(commands.get());
    expect_true(reach_top_bar_now_playing_build_render_commands(&input, commands.get()) == REACH_OK,
                "playing hovered builds");
    expect_true(count_commands(*commands, REACH_RENDER_COMMAND_VECTOR_ICON) == 4,
                "playing hovered reveals previous, play/pause and next glyphs");
}

static void test_idle_at_rest_and_hovered()
{
    reach_theme theme = *reach_theme_for_mode(REACH_THEME_MODE_DARK);
    reach_top_bar_now_playing_model model = {};
    model.visible = 0;

    reach_top_bar_now_playing_layout layout = {};
    layout.bounds = {0.0f, 6.0f, 20.0f, 21.4f};
    layout.cover = {2.0f, 8.7f, 16.0f, 16.0f};

    reach_top_bar_now_playing_render_input input = {};
    input.theme = &theme;
    input.model = &model;
    input.layout = &layout;
    input.dpi_scale = 1.0f;

    auto commands = std::make_unique<reach_render_command_buffer>();
    expect_true(reach_top_bar_now_playing_build_render_commands(&input, commands.get()) == REACH_OK,
                "idle at rest builds");
    expect_true(count_commands(*commands, REACH_RENDER_COMMAND_VECTOR_ICON) == 1,
                "idle at rest draws the note glyph");
    expect_true(count_commands(*commands, REACH_RENDER_COMMAND_TEXT) == 0,
                "idle at rest draws no text");

    input.hovered = 1;
    layout.bounds.width = 130.0f;
    layout.text = {26.0f, 6.0f, 94.0f, 21.4f};
    reach_render_command_buffer_clear(commands.get());
    expect_true(reach_top_bar_now_playing_build_render_commands(&input, commands.get()) == REACH_OK,
                "idle hovered builds");
    expect_true(count_commands(*commands, REACH_RENDER_COMMAND_TEXT) == 1,
                "idle hovered shows Open music app label");
}

int main()
{
    test_playing_at_rest_and_hovered();
    test_idle_at_rest_and_hovered();
    if (failures != 0)
    {
        std::fprintf(stderr, "%d Now Playing animation test(s) failed\n", failures);
        return 1;
    }
    std::printf("Now Playing animation tests passed\n");
    return 0;
}
