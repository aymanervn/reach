#include "motion_clock_test_support.h"
#include "reach/support/util.h"
#include "reach/apps/settings/settings.h"
#include "reach/features/common/ui_controls.h"

#include <memory>
#include <stdio.h>

static int failures = 0;
static void expect_true(int value, const char *message)
{
    if (!value)
    {
        ++failures;
        printf("FAIL: %s\n", message);
    }
}
static int equals_ascii(const uint16_t *value, const char *expected)
{
    size_t index = 0;
    while (expected[index] != 0 && value[index] == (uint16_t)(unsigned char)expected[index])
        ++index;
    return expected[index] == 0 && value[index] == 0;
}
static reach_windows_update_list sample_updates(size_t count)
{
    reach_windows_update_list updates = {};
    updates.count = count;
    for (size_t index = 0; index < count; ++index)
    {
        reach_copy_ascii_to_utf16(updates.updates[index].identity.update_id,
                                  REACH_WINDOWS_UPDATE_ID_CAPACITY,
                                  index == 0 ? "security-id" : "optional-id");
        updates.updates[index].identity.revision_number = (int32_t)index + 1;
        reach_copy_ascii_to_utf16(
            updates.updates[index].identity.title, REACH_WINDOWS_UPDATE_TEXT_CAPACITY,
            index == 0 ? "2026-06 Cumulative Update for Windows 11" : "Optional language feature");
        reach_copy_ascii_to_utf16(updates.updates[index].identity.kb_article_ids,
                                  REACH_WINDOWS_UPDATE_METADATA_CAPACITY, "KB123456");
        reach_copy_ascii_to_utf16(updates.updates[index].categories,
                                  REACH_WINDOWS_UPDATE_METADATA_CAPACITY,
                                  index == 0 ? "Products; Security Updates" : "Feature Packs");
    }
    return updates;
}
static void test_policy(void)
{
    reach_windows_update_list updates = sample_updates(2);
    reach_windows_update_apply_default_selection(&updates);
    expect_true(updates.updates[0].selected, "security-maintenance update is selected");
    expect_true(!updates.updates[1].selected, "unrelated update is not selected");
    expect_true(equals_ascii(updates.updates[0].selected_reason, "SecurityMaintenance"),
                "selected reason is recorded");
    expect_true(equals_ascii(reach_windows_update_state_label(
                                 REACH_WINDOWS_UPDATE_INSTALLED_REBOOT_REQUIRED),
                             "Installed - restart required"),
                "reboot-required is not labelled failed");
}

static void test_required_security_maintenance_classifications(void)
{
    static const char *kb_ids[] = {"890830", "KB5007651", "2267602"};
    for (const char *kb_id : kb_ids)
    {
        reach_windows_update_item update = {};
        reach_copy_ascii_to_utf16(update.identity.title, REACH_WINDOWS_UPDATE_TEXT_CAPACITY,
                                  "Update with no classification metadata");
        reach_copy_ascii_to_utf16(update.identity.kb_article_ids,
                                  REACH_WINDOWS_UPDATE_METADATA_CAPACITY, kb_id);
        expect_true(reach_windows_update_matches_security_maintenance(&update),
                    "required security-maintenance KB is selected explicitly");
    }

    reach_windows_update_item os_security_update = {};
    reach_copy_ascii_to_utf16(os_security_update.identity.title, REACH_WINDOWS_UPDATE_TEXT_CAPACITY,
                              "2026-06 Security Update");
    reach_copy_ascii_to_utf16(os_security_update.identity.kb_article_ids,
                              REACH_WINDOWS_UPDATE_METADATA_CAPACITY, "5094126");
    expect_true(reach_windows_update_matches_security_maintenance(&os_security_update),
                "OS security update is selected by title");

    reach_windows_update_item unrelated = {};
    reach_copy_ascii_to_utf16(unrelated.identity.title, REACH_WINDOWS_UPDATE_TEXT_CAPACITY,
                              "Optional update");
    reach_copy_ascii_to_utf16(unrelated.identity.kb_article_ids,
                              REACH_WINDOWS_UPDATE_METADATA_CAPACITY,
                              "1890830, 50076510, 12267602");
    expect_true(!reach_windows_update_matches_security_maintenance(&unrelated),
                "partial KB matches are rejected");
}
static void test_navigation_pages(void)
{
    std::unique_ptr<reach_settings_model> model(new reach_settings_model());
    reach_settings_model_init(model.get());

    size_t nav_count = 0;
    const reach_settings_nav_item *nav = reach_settings_nav_items(&nav_count);
    expect_true(nav_count == REACH_SETTINGS_NAV_ITEM_COUNT, "settings exposes all nav items");
    expect_true(nav[0].page == REACH_SETTINGS_PAGE_WIFI && equals_ascii(nav[0].label, "Wi-Fi"),
                "first nav item is Wi-Fi");
    expect_true(nav[nav_count - 1].page == REACH_SETTINGS_PAGE_UPDATE &&
                    equals_ascii(nav[nav_count - 1].label, "Updates"),
                "last nav item is Updates");
    expect_true(reach_motion_value(&model->nav_selection) == 0.0f &&
                    !reach_motion_active(&model->nav_selection),
                "navigation indicator starts settled on Wi-Fi");

    reach_settings_model_select_page(model.get(), REACH_SETTINGS_PAGE_UPDATE);
    expect_true(model->selected_page == REACH_SETTINGS_PAGE_UPDATE,
                "page state updates immediately");
    expect_true(model->nav_selection.to == (float)(nav_count - 1) &&
                    reach_motion_active(&model->nav_selection),
                "page selection starts the navigation indicator animation");
    model->nav_selection.started_seconds -= 0.11;
    float interrupted_position = reach_motion_value(&model->nav_selection);
    expect_true(interrupted_position > 0.0f && interrupted_position < 7.0f,
                "navigation indicator travels between rows");

    reach_motion interrupted_motion = model->nav_selection;
    reach_settings_model_select_page(model.get(), REACH_SETTINGS_PAGE_ACCOUNT);
    expect_true(
        model->nav_selection.from ==
                reach_motion_value_at(&interrupted_motion, model->nav_selection.started_seconds) &&
            model->nav_selection.to == 2.0f,
        "navigation indicator retargets from its exact event-time position");
    double retarget_elapsed = model->nav_selection.started_seconds;
    reach_settings_model_select_page(model.get(), REACH_SETTINGS_PAGE_ACCOUNT);
    expect_true(model->nav_selection.started_seconds == retarget_elapsed,
                "selecting the current page does not restart the indicator");
    model->nav_selection.started_seconds -= 1.0;
    expect_true(reach_motion_value(&model->nav_selection) == 2.0f &&
                    !reach_motion_active(&model->nav_selection),
                "navigation indicator settles on its destination");

    reach_settings_model_select_page(model.get(), (reach_settings_page)99);
    expect_true(model->selected_page == REACH_SETTINGS_PAGE_ACCOUNT &&
                    reach_motion_value(&model->nav_selection) == 2.0f,
                "invalid page selection is ignored");
}
static void test_model_and_interaction(void)
{
    std::unique_ptr<reach_settings_model> model(new reach_settings_model());
    std::unique_ptr<reach_windows_update_list> updates(
        new reach_windows_update_list(sample_updates(2)));
    reach_settings_model_init(model.get());
    expect_true(model->update_page_state == REACH_SETTINGS_UPDATE_NOT_SCANNED,
                "initial state is not scanned");
    expect_true(reach_settings_model_selected_update_count(model.get()) == 0,
                "install starts disabled");

    reach_settings_model_begin_update_scan(model.get());
    expect_true(model->update_page_state == REACH_SETTINGS_UPDATE_SCANNING,
                "scan enters scanning state");
    reach_settings_model_apply_update_scan(model.get(), updates.get(), 0);
    expect_true(model->update_page_state == REACH_SETTINGS_UPDATE_AVAILABLE,
                "successful scan enters available state");
    expect_true(reach_settings_model_selected_update_count(model.get()) == 1,
                "security update is selected by default");
    reach_settings_model_toggle_update(model.get(), 1);
    expect_true(reach_settings_model_selected_update_count(model.get()) == 2,
                "independent checkbox supports multiple selection");
    expect_true(equals_ascii(model->update_list.updates[1].selected_reason, "Manual"),
                "manual checkbox reason is recorded");
    reach_settings_model_toggle_update(model.get(), 0);
    expect_true(!model->update_list.updates[0].selected, "selected update can be deselected");
}
static void test_scroll_and_operation_states(void)
{
    std::unique_ptr<reach_settings_model> model(new reach_settings_model());
    std::unique_ptr<reach_windows_update_operation_result> result(
        new reach_windows_update_operation_result());
    reach_settings_model_init(model.get());
    model->update_list = sample_updates(12);
    reach_scroll_view_set_extents(&model->update_scroll, 600.0f, 100.0f);
    reach_settings_model_scroll_updates(model.get(), 120.0f);
    expect_true(reach_scroll_view_position(&model->update_scroll) == 120.0f,
                "update list scrolls down");
    reach_settings_model_scroll_updates(model.get(), -40.0f);
    expect_true(reach_scroll_view_position(&model->update_scroll) == 80.0f,
                "update list scrolls up");

    result->overall_reboot_required = 1;
    result->per_update_result_count = 1;
    result->per_update_results[0] = model->update_list.updates[0];
    result->per_update_results[0].state = REACH_WINDOWS_UPDATE_INSTALLED_REBOOT_REQUIRED;
    reach_settings_model_apply_update_operation(model.get(), result.get());
    *result = {};
    result->failure_class = REACH_WINDOWS_UPDATE_NOT_ELEVATED;
    result->overall_install_hresult = (int32_t)0x80240044u;
    reach_settings_model_apply_update_operation(model.get(), result.get());
    expect_true(model->update_page_state == REACH_SETTINGS_UPDATE_ERROR,
                "not elevated is structured as an error state");
}
static void test_multiple_update_results(void)
{
    std::unique_ptr<reach_settings_model> model(new reach_settings_model());
    std::unique_ptr<reach_windows_update_operation_result> operation(
        new reach_windows_update_operation_result());
    reach_settings_model_init(model.get());
    model->update_list = sample_updates(2);
    operation->per_update_result_count = 2;
    operation->per_update_results[0] = model->update_list.updates[0];
    operation->per_update_results[0].state = REACH_WINDOWS_UPDATE_VERIFIED_INSTALLED;
    operation->per_update_results[1] = model->update_list.updates[1];
    operation->per_update_results[1].state = REACH_WINDOWS_UPDATE_FAILED;
    operation->per_update_results[1].failure_class = REACH_WINDOWS_UPDATE_DOWNLOAD_FAILED;
    operation->failure_class = REACH_WINDOWS_UPDATE_DOWNLOAD_FAILED;
    reach_settings_model_apply_update_operation(model.get(), operation.get());
    expect_true(model->update_list.updates[0].state == REACH_WINDOWS_UPDATE_VERIFIED_INSTALLED,
                "first update keeps its independent successful result");
    expect_true(model->update_list.updates[1].state == REACH_WINDOWS_UPDATE_FAILED,
                "second update keeps its independent failed result");
}
static void test_power_timers(void)
{
    std::unique_ptr<reach_settings_model> model(new reach_settings_model());
    reach_settings_model_init(model.get());

    expect_true(reach_settings_model_power_minutes(model.get(),
                                                   REACH_SETTINGS_POWER_TIMER_SCREEN_OFF) == 10,
                "screen-off timer defaults to 10 minutes");
    expect_true(reach_settings_model_power_minutes(model.get(), REACH_SETTINGS_POWER_TIMER_SLEEP) ==
                    30,
                "sleep timer defaults to 30 minutes");
    expect_true(reach_settings_power_option_minutes(REACH_SETTINGS_POWER_TIMER_SLEEP, 0) == 0,
                "first option of every timer is never");
    expect_true(
        equals_ascii(reach_settings_power_option_label(REACH_SETTINGS_POWER_TIMER_SHUTDOWN, 0),
                     "Never"),
        "never option is labelled");

    reach_settings_model_set_power_minutes(model.get(), REACH_SETTINGS_POWER_TIMER_SLEEP, 45);
    expect_true(model->power_selected[REACH_SETTINGS_POWER_TIMER_SLEEP] ==
                    REACH_SETTINGS_POWER_CUSTOM_OPTION,
                "off-preset config value selects the custom option");
    expect_true(equals_ascii(model
                                 ->power_custom_edits[REACH_SETTINGS_POWER_TIMER_SLEEP]
                                                     [REACH_SETTINGS_POWER_FIELD_HOURS]
                                 .text,
                             "0") &&
                    equals_ascii(model
                                     ->power_custom_edits[REACH_SETTINGS_POWER_TIMER_SLEEP]
                                                         [REACH_SETTINGS_POWER_FIELD_MINUTES]
                                     .text,
                                 "45"),
                "off-preset config value seeds the custom hour and minute boxes");
    expect_true(reach_settings_model_power_minutes(model.get(), REACH_SETTINGS_POWER_TIMER_SLEEP) ==
                    45,
                "raw config value is preserved");
    expect_true(!reach_motion_active(&model->power_selection[REACH_SETTINGS_POWER_TIMER_SLEEP]),
                "seeding from config does not animate");

    model->selected_page = REACH_SETTINGS_PAGE_POWER_SLEEP;
    reach_settings_model_select_power_option(model.get(), REACH_SETTINGS_POWER_TIMER_LOCK, 2);
    expect_true(reach_settings_model_power_minutes(model.get(), REACH_SETTINGS_POWER_TIMER_LOCK) ==
                    5,
                "selecting an option applies its minutes");
    expect_true(reach_motion_active(&model->power_selection[REACH_SETTINGS_POWER_TIMER_LOCK]),
                "selecting an option starts the cross-fade animation");
    const auto &selection = model->power_selection[REACH_SETTINGS_POWER_TIMER_LOCK];
    expect_true(reach_settings_model_visual_deadline(model.get()) ==
                        reach_motion_deadline(&selection) &&
                    !reach_settings_model_finish_visual_motion_at(model.get(),
                                                                  selection.started_seconds + .1),
                "in-flight selection publishes one cleanup wake without sampled updates");
    model->selected_page = REACH_SETTINGS_PAGE_THEME;
    expect_true(reach_settings_model_visual_deadline(model.get()) == 0,
                "hidden power content publishes no visual cleanup wake");
    model->selected_page = REACH_SETTINGS_PAGE_POWER_SLEEP;
    expect_true(reach_settings_model_finish_visual_motion_at(
                    model.get(), reach_motion_deadline(
                                     &model->power_selection[REACH_SETTINGS_POWER_TIMER_LOCK])),
                "endpoint sampling reports the final animation update");
    expect_true(!reach_motion_active(&model->power_selection[REACH_SETTINGS_POWER_TIMER_LOCK]),
                "animation completes after its duration");
    expect_true(reach_settings_model_visual_deadline(model.get()) == 0 &&
                    !reach_settings_model_finish_visual_motion_at(model.get(),
                                                                  reach_motion_now_seconds() + 1),
                "completed selection does not repeat cleanup work");
}
static void test_power_apply_tracking(void)
{
    std::unique_ptr<reach_settings_model> model(new reach_settings_model());
    reach_settings_model_init(model.get());

    expect_true(!reach_settings_model_power_dirty(model.get()),
                "freshly initialized model has nothing to apply");
    reach_settings_model_select_power_option(model.get(), REACH_SETTINGS_POWER_TIMER_SLEEP, 1);
    expect_true(reach_settings_model_power_dirty(model.get()),
                "changing an option marks the page dirty");
    reach_settings_model_power_mark_applied(model.get());
    expect_true(!reach_settings_model_power_dirty(model.get()), "applying clears the dirty state");
    reach_settings_model_select_power_option(model.get(), REACH_SETTINGS_POWER_TIMER_SLEEP, 0);
    reach_settings_model_select_power_option(model.get(), REACH_SETTINGS_POWER_TIMER_SLEEP, 1);
    expect_true(!reach_settings_model_power_dirty(model.get()),
                "returning to the applied value clears the dirty state");
}
static void test_power_custom_textbox(void)
{
    std::unique_ptr<reach_settings_model> model(new reach_settings_model());
    reach_settings_model_init(model.get());

    expect_true(!reach_settings_model_power_insert_char(model.get(), (uint16_t)'7'),
                "typing without focus is ignored");
    reach_settings_model_power_focus_custom(model.get(), REACH_SETTINGS_POWER_TIMER_SLEEP,
                                            REACH_SETTINGS_POWER_FIELD_MINUTES);
    expect_true(model->power_focused_timer == REACH_SETTINGS_POWER_TIMER_SLEEP &&
                    model->power_focused_field == REACH_SETTINGS_POWER_FIELD_MINUTES,
                "clicking a custom box focuses it");
    expect_true(model->power_selected[REACH_SETTINGS_POWER_TIMER_SLEEP] ==
                    REACH_SETTINGS_POWER_CUSTOM_OPTION,
                "focusing a custom box selects the custom option");
    expect_true(equals_ascii(model
                                 ->power_custom_edits[REACH_SETTINGS_POWER_TIMER_SLEEP]
                                                     [REACH_SETTINGS_POWER_FIELD_HOURS]
                                 .text,
                             "0") &&
                    equals_ascii(model
                                     ->power_custom_edits[REACH_SETTINGS_POWER_TIMER_SLEEP]
                                                         [REACH_SETTINGS_POWER_FIELD_MINUTES]
                                     .text,
                                 "30"),
                "custom boxes are seeded from the current minutes");

    expect_true(!reach_settings_model_power_insert_char(model.get(), (uint16_t)'x'),
                "non-digit characters are rejected");
    expect_true(reach_settings_model_power_insert_char(model.get(), (uint16_t)'7'),
                "digits replace the seeded selection");
    expect_true(reach_settings_model_power_insert_char(model.get(), (uint16_t)'5'),
                "digits append at the caret");
    expect_true(reach_settings_model_power_minutes(model.get(), REACH_SETTINGS_POWER_TIMER_SLEEP) ==
                    75,
                "typed minutes update the pending value");
    expect_true(reach_settings_model_power_dirty(model.get()),
                "typed custom minutes mark the page dirty");

    reach_text_edit_modifiers no_mods = {};
    expect_true(reach_settings_model_power_handle_edit_key(model.get(),
                                                           REACH_TEXT_EDIT_KEY_BACKSPACE, no_mods),
                "backspace edits the focused box");
    expect_true(reach_settings_model_power_minutes(model.get(), REACH_SETTINGS_POWER_TIMER_SLEEP) ==
                    7,
                "backspace re-parses the pending minutes");

    reach_settings_model_power_focus_custom(model.get(), REACH_SETTINGS_POWER_TIMER_SLEEP,
                                            REACH_SETTINGS_POWER_FIELD_HOURS);
    expect_true(reach_settings_model_power_insert_char(model.get(), (uint16_t)'2'),
                "hour box accepts digits");
    expect_true(reach_settings_model_power_minutes(model.get(), REACH_SETTINGS_POWER_TIMER_SLEEP) ==
                    2 * 60 + 7,
                "hours and minutes combine into the pending value");

    reach_settings_model_power_blur(model.get());
    expect_true(model->power_focused_timer == -1, "blur releases focus");
    expect_true(equals_ascii(model
                                 ->power_custom_edits[REACH_SETTINGS_POWER_TIMER_SLEEP]
                                                     [REACH_SETTINGS_POWER_FIELD_HOURS]
                                 .text,
                             "2") &&
                    equals_ascii(model
                                     ->power_custom_edits[REACH_SETTINGS_POWER_TIMER_SLEEP]
                                                         [REACH_SETTINGS_POWER_FIELD_MINUTES]
                                     .text,
                                 "7"),
                "blur keeps the normalized hour and minute values");
}

static void test_power_wait_apps_toggle(void)
{
    std::unique_ptr<reach_settings_model> model(new reach_settings_model());
    reach_settings_model_init(model.get());

    expect_true(reach_settings_power_timer_supports_wait(REACH_SETTINGS_POWER_TIMER_SLEEP) &&
                    reach_settings_power_timer_supports_wait(REACH_SETTINGS_POWER_TIMER_SHUTDOWN) &&
                    reach_settings_power_timer_supports_wait(REACH_SETTINGS_POWER_TIMER_RESTART),
                "sleep, shutdown, and restart offer the wait-for-apps toggle");
    expect_true(!reach_settings_power_timer_supports_wait(REACH_SETTINGS_POWER_TIMER_LOCK),
                "lock has no wait-for-apps toggle");
    expect_true(reach_settings_model_power_wait_apps(model.get(), REACH_SETTINGS_POWER_TIMER_SLEEP),
                "sleep wait-for-apps default matches the active configuration");

    expect_true(
        reach_settings_model_toggle_power_wait_apps(model.get(), REACH_SETTINGS_POWER_TIMER_SLEEP),
        "toggling a supported row is accepted");
    expect_true(
        reach_settings_model_power_wait_apps(model.get(), REACH_SETTINGS_POWER_TIMER_SLEEP) == 0,
        "toggling turns the flag off");
    const reach_motion *toggle = &model->power_wait_toggles[REACH_SETTINGS_POWER_TIMER_SLEEP];
    expect_true(reach_motion_active(toggle), "toggling animates the switch");
    expect_true(!reach_motion_active(&model->power_selection[REACH_SETTINGS_POWER_TIMER_SLEEP]),
                "toggle motion does not require scalar frames");
    expect_true(reach_motion_value_at(toggle, reach_motion_deadline(toggle)) == 0.0f,
                "toggle animation completes after its duration");
    expect_true(reach_settings_model_power_dirty(model.get()), "toggling marks the page dirty");
    reach_settings_model_power_mark_applied(model.get());
    expect_true(!reach_settings_model_power_dirty(model.get()),
                "applying clears the wait-for-apps dirty state");
    expect_true(reach_settings_model_toggle_power_wait_apps(model.get(),
                                                            REACH_SETTINGS_POWER_TIMER_SLEEP) &&
                    reach_settings_model_toggle_power_wait_apps(model.get(),
                                                                REACH_SETTINGS_POWER_TIMER_SLEEP) &&
                    !reach_settings_model_power_dirty(model.get()),
                "toggling twice returns to the applied state");

    expect_true(
        !reach_settings_model_toggle_power_wait_apps(model.get(), REACH_SETTINGS_POWER_TIMER_LOCK),
        "toggling the lock row is rejected");
    expect_true(!reach_settings_model_toggle_power_wait_apps(model.get(),
                                                             REACH_SETTINGS_POWER_TIMER_SCREEN_OFF),
                "toggling the screen-off row is rejected");
    reach_settings_model_set_power_wait_apps(model.get(), REACH_SETTINGS_POWER_TIMER_LOCK, 1);
    expect_true(!reach_settings_model_power_wait_apps(model.get(), REACH_SETTINGS_POWER_TIMER_LOCK),
                "setting the lock row wait flag is ignored");
}

static void test_account_model_and_layout(void)
{
    std::unique_ptr<reach_settings_model> model(new reach_settings_model());
    reach_settings_model_init(model.get());
    expect_true(reach_settings_account_initial(model.get()) == (uint16_t)'?',
                "missing account name falls back to placeholder initial");

    uint16_t display[REACH_SETTINGS_ACCOUNT_NAME_CAPACITY] = {};
    uint16_t user[REACH_SETTINGS_ACCOUNT_NAME_CAPACITY] = {};
    reach_copy_ascii_to_utf16(display, REACH_SETTINGS_ACCOUNT_NAME_CAPACITY, "aymane");
    reach_copy_ascii_to_utf16(user, REACH_SETTINGS_ACCOUNT_NAME_CAPACITY, "aymane");
    reach_settings_model_set_account(model.get(), display, user, 1, 42);
    expect_true(equals_ascii(model->account_display_name, "aymane"),
                "account display name is stored");
    expect_true(model->account_is_admin == 1 && model->account_picture == 42,
                "account type and picture are stored");
    expect_true(reach_settings_account_initial(model.get()) == (uint16_t)'A',
                "account initial is uppercased");
    expect_true(equals_ascii(reach_settings_account_type_label(1), "Administrator"),
                "admin account is labelled Administrator");
    expect_true(equals_ascii(reach_settings_account_type_label(0), "Standard user"),
                "non-admin account is labelled Standard user");

    reach_rect_f32 bounds = {0.0f, 0.0f, 900.0f, 600.0f};
    reach_settings_model_select_page(model.get(), REACH_SETTINGS_PAGE_ACCOUNT);
    reach_settings_layout layout =
        reach_settings_layout_for_bounds(bounds, nullptr, 1.0f, model.get());
    expect_true(layout.account_card.width > 0.0f && layout.account_avatar.width > 0.0f,
                "account page lays out the profile card");
    expect_true(layout.account_password_button.width > 0.0f,
                "account page lays out the change password button");

    reach_settings_hit_result hit = reach_settings_hit_test(
        &layout, layout.account_password_button.x + 1.0f, layout.account_password_button.y + 1.0f);
    expect_true(hit.type == REACH_SETTINGS_HIT_ACCOUNT_PASSWORD,
                "change password button is hit-testable");

    hit = reach_settings_hit_test(
        &layout, layout.account_password_fields[REACH_SETTINGS_ACCOUNT_FIELD_NEW].x + 1.0f,
        layout.account_password_fields[REACH_SETTINGS_ACCOUNT_FIELD_NEW].y + 1.0f);
    expect_true(hit.type == REACH_SETTINGS_HIT_ACCOUNT_PASSWORD_FIELD &&
                    hit.account_field == REACH_SETTINGS_ACCOUNT_FIELD_NEW,
                "password fields are hit-testable");

    reach_settings_model_select_page(model.get(), REACH_SETTINGS_PAGE_WIFI);
    layout = reach_settings_layout_for_bounds(bounds, nullptr, 1.0f, model.get());
    hit = reach_settings_hit_test(&layout, 500.0f, 300.0f);
    expect_true(hit.type != REACH_SETTINGS_HIT_ACCOUNT_PASSWORD,
                "account controls are absent on other pages");
}

static void test_display_theme_preferences(void)
{
    std::unique_ptr<reach_settings_model> model(new reach_settings_model());
    reach_settings_model_init(model.get());
    reach_settings_model_set_light_theme(model.get(), 0);
    expect_true(reach_settings_model_select_light_theme(model.get(), 1),
                "Reach theme accepts an explicit light selection");
    expect_true(reach_settings_model_light_theme(model.get()),
                "Reach theme stores the selected light mode");
    expect_true(model->theme_reach_selection.to == 1.0f,
                "Reach theme selector animates toward light");
    expect_true(!reach_settings_model_select_light_theme(model.get(), 1),
                "reselecting the active Reach theme is unchanged");
    expect_true(reach_settings_model_select_light_theme(model.get(), 0),
                "Reach theme accepts an explicit dark selection");
    expect_true(model->theme_reach_selection.to == 0.0f,
                "Reach theme selector animates toward dark");

    expect_true(reach_settings_model_windows_system_theme(model.get()) ==
                    REACH_CONFIG_THEME_FOLLOW_REACH,
                "Windows mode follows Reach by default");
    expect_true(reach_settings_model_windows_app_theme(model.get()) ==
                    REACH_CONFIG_THEME_FOLLOW_REACH,
                "app mode follows Reach by default");
    expect_true(
        reach_settings_model_select_windows_system_theme(model.get(), REACH_CONFIG_THEME_LIGHT),
        "Windows mode accepts an explicit light override");
    expect_true(reach_settings_model_select_windows_app_theme(model.get(), REACH_CONFIG_THEME_DARK),
                "app mode accepts an explicit dark override");
    expect_true(reach_settings_model_windows_system_theme(model.get()) == REACH_CONFIG_THEME_LIGHT,
                "Windows mode stores its independent override");
    expect_true(reach_settings_model_windows_app_theme(model.get()) == REACH_CONFIG_THEME_DARK,
                "app mode stores its independent override");
    expect_true(!reach_settings_model_select_windows_app_theme(model.get(),
                                                               (reach_config_theme_preference)99),
                "invalid app theme preferences are rejected");
    expect_true(reach_settings_model_select_windows_system_theme(model.get(),
                                                                 REACH_CONFIG_THEME_FOLLOW_REACH),
                "Windows mode can return to Reach synchronization");
}

static void test_segmented_control_choice_counts(void)
{
    reach_rect_f32 control = {100.0f, 40.0f, 300.0f, 30.0f};
    expect_true(reach_ui_segmented_control_index_at(control, 2, 249.0f, 55.0f) == 0,
                "two-way segmented control maps its first choice");
    expect_true(reach_ui_segmented_control_index_at(control, 2, 250.0f, 55.0f) == 1,
                "two-way segmented control maps its second choice");
    expect_true(reach_ui_segmented_control_index_at(control, 3, 149.0f, 55.0f) == 0,
                "three-way segmented control maps its first choice");
    expect_true(reach_ui_segmented_control_index_at(control, 3, 250.0f, 55.0f) == 1,
                "three-way segmented control maps its middle choice");
    expect_true(reach_ui_segmented_control_index_at(control, 3, 399.0f, 55.0f) == 2,
                "three-way segmented control maps its final choice");
    expect_true(reach_ui_segmented_control_index_at(control, 4, 174.0f, 55.0f) == 0,
                "four-way segmented control maps its first choice");
    expect_true(reach_ui_segmented_control_index_at(control, 4, 175.0f, 55.0f) == 1,
                "four-way segmented control maps its second choice");
    expect_true(reach_ui_segmented_control_index_at(control, 4, 399.0f, 55.0f) == 3,
                "four-way segmented control maps its final choice");
    expect_true(reach_ui_segmented_control_index_at(control, 4, 400.0f, 55.0f) < 0,
                "segmented control excludes its far edge");
    expect_true(reach_ui_segmented_control_index_at(control, 0, 200.0f, 55.0f) < 0,
                "segmented control rejects an empty choice list");
}

static void test_account_password_form(void)
{
    std::unique_ptr<reach_settings_model> model(new reach_settings_model());
    reach_settings_model_init(model.get());
    expect_true(model->account_focused_field < 0, "password fields start unfocused");

    expect_true(!reach_settings_model_account_insert_char(model.get(), (uint16_t)'a'),
                "typing without focus is ignored");
    expect_true(!reach_settings_model_account_submit_ready(model.get()),
                "empty new password cannot be submitted");
    expect_true(model->account_status == REACH_SETTINGS_ACCOUNT_STATUS_EMPTY,
                "empty submit reports the empty status");

    reach_settings_model_account_focus_password(model.get(), REACH_SETTINGS_ACCOUNT_FIELD_NEW);
    expect_true(model->account_focused_field == REACH_SETTINGS_ACCOUNT_FIELD_NEW,
                "field focus is tracked");
    expect_true(model->account_status == REACH_SETTINGS_ACCOUNT_STATUS_NONE,
                "focusing a field clears the status");
    reach_settings_model_account_insert_char(model.get(), (uint16_t)'x');
    reach_settings_model_account_focus_password(model.get(), REACH_SETTINGS_ACCOUNT_FIELD_CONFIRM);
    reach_settings_model_account_insert_char(model.get(), (uint16_t)'y');
    expect_true(!reach_settings_model_account_submit_ready(model.get()),
                "mismatched confirmation cannot be submitted");
    expect_true(model->account_status == REACH_SETTINGS_ACCOUNT_STATUS_MISMATCH,
                "mismatch reports the mismatch status");

    reach_settings_model_account_focus_password(model.get(), REACH_SETTINGS_ACCOUNT_FIELD_CONFIRM);
    reach_settings_model_account_insert_char(model.get(), (uint16_t)'x');
    expect_true(reach_settings_model_account_submit_ready(model.get()),
                "matching passwords can be submitted");

    reach_settings_model_account_apply_status(model.get(), REACH_SETTINGS_ACCOUNT_STATUS_SUCCESS);
    expect_true(model->account_status == REACH_SETTINGS_ACCOUNT_STATUS_SUCCESS &&
                    model->account_password_edits[REACH_SETTINGS_ACCOUNT_FIELD_NEW].length == 0 &&
                    model->account_focused_field < 0,
                "successful change clears and blurs the form");
    expect_true(
        equals_ascii(reach_settings_account_status_message(REACH_SETTINGS_ACCOUNT_STATUS_SUCCESS),
                     "Password changed"),
        "success status has a message");
}

static void test_button_press_feedback(void)
{
    std::unique_ptr<reach_settings_model> model(new reach_settings_model());
    reach_settings_model_init(model.get());
    expect_true(reach_settings_model_button_press_motion(model.get(),
                                                         REACH_SETTINGS_HIT_POWER_APPLY) == nullptr,
                "buttons start without feedback intent");
    reach_pressable_feedback_style feedback = {};
    feedback.motion = &model->button_press_feedback;
    feedback.pressed_value = 1.0f;
    reach_pressable_result result = {};
    reach_pressable_press(&model->button_pressable, REACH_POINTER_BUTTON_PRIMARY,
                          REACH_SETTINGS_HIT_POWER_APPLY, REACH_SETTINGS_HIT_POWER_APPLY, &feedback,
                          &result);
    const reach_motion *motion =
        reach_settings_model_button_press_motion(model.get(), REACH_SETTINGS_HIT_POWER_APPLY);
    expect_true(motion == &model->button_press_feedback && motion->to == 1.0f,
                "pressed target publishes full feedback intent");
    expect_true(reach_settings_model_button_press_motion(
                    model.get(), REACH_SETTINGS_HIT_ACCOUNT_PASSWORD) == nullptr,
                "other buttons have no feedback descriptor");
    reach_test_motion_clock_advance(0.05);
    reach_pressable_release(&model->button_pressable, REACH_POINTER_BUTTON_PRIMARY,
                            REACH_SETTINGS_HIT_POWER_APPLY, &feedback, &result);
    expect_true(reach_motion_active(motion), "release starts the retained fade");
    float mid = reach_motion_value_at(motion, motion->started_seconds + 0.05);
    expect_true(mid > 0.0f && mid < 1.0f, "press fades on an absolute timeline");
    expect_true(reach_motion_value_at(motion, reach_motion_deadline(motion)) == 0.0f,
                "press reaches its endpoint without model ticks");
    model->button_press_feedback.started_seconds = reach_motion_now_seconds() - 1.0;
    reach_pressable_settle_feedback(&model->button_pressable, &feedback);
    expect_true(reach_pressable_feedback_index(&model->button_pressable) ==
                    REACH_PRESSABLE_FEEDBACK_NONE,
                "settled input feedback clears the target");
}

static void test_top_bar_preferences(void)
{
    std::unique_ptr<reach_settings_model> model(new reach_settings_model());
    reach_settings_model_init(model.get());

    expect_true(reach_settings_model_top_bar_style(model.get()) ==
                    REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT,
                "top bar defaults to transparent style");
    expect_true(reach_settings_model_top_bar_mode(model.get()) == REACH_CONFIG_TOP_BAR_MODE_STATIC,
                "top bar defaults to static mode");
    expect_true(reach_motion_value(&model->top_bar_mode_toggle) == 0.0f,
                "static mode presents auto hide as disabled");

    expect_true(
        reach_settings_model_select_top_bar_style(model.get(), REACH_CONFIG_TOP_BAR_STYLE_UNIFIED),
        "top bar style can select unified");
    expect_true(reach_settings_model_top_bar_style(model.get()) ==
                    REACH_CONFIG_TOP_BAR_STYLE_UNIFIED,
                "top bar style stores unified");
    reach_test_motion_clock_advance(0.05);
    expect_true(reach_settings_model_select_top_bar_style(model.get(),
                                                          REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT),
                "top bar style can select transparent");
    expect_true(reach_settings_model_top_bar_style(model.get()) ==
                    REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT,
                "top bar style stores transparent");
    expect_true(model->top_bar_style_selection.to == 2.0f,
                "top bar style selector targets transparent");
    expect_true(
        !reach_settings_model_select_top_bar_style(model.get(), (reach_config_top_bar_style)99),
        "top bar style rejects invalid selections");
    expect_true(reach_settings_model_toggle_top_bar_mode(model.get()), "top bar mode can toggle");
    expect_true(reach_settings_model_top_bar_mode(model.get()) == REACH_CONFIG_TOP_BAR_MODE_DYNAMIC,
                "top bar mode toggles to dynamic");
    expect_true(model->top_bar_mode_toggle.to == 1.0f,
                "dynamic mode presents auto hide as enabled");
    expect_true(reach_motion_active(&model->top_bar_style_selection),
                "top bar preference changes animate their toggles");

    expect_true(reach_settings_model_top_bar_overlay(model.get()) == 0,
                "top bar defaults to moving windows");
    expect_true(reach_motion_value(&model->top_bar_push_toggle) == 1.0f,
                "moving windows presents the toggle as enabled");
    expect_true(reach_settings_model_toggle_top_bar_overlay(model.get()) == 1,
                "top bar overlay can toggle");
    expect_true(reach_settings_model_top_bar_overlay(model.get()) == 1,
                "top bar overlay toggles to overlaying windows");
    expect_true(model->top_bar_push_toggle.to == 0.0f,
                "overlaying windows presents the toggle as disabled");
    expect_true(reach_settings_model_toggle_top_bar_overlay(model.get()) == 1,
                "toggling the overlay back also reports a toggle");
    expect_true(reach_settings_model_top_bar_overlay(model.get()) == 0 &&
                    model->top_bar_push_toggle.to == 1.0f,
                "second toggle returns to moving windows");
    reach_settings_model_toggle_top_bar_overlay(model.get());
    reach_settings_model_set_top_bar_overlay(model.get(), 0);
    expect_true(reach_settings_model_top_bar_overlay(model.get()) == 0,
                "top bar overlay can be restored from the snapshot");
    expect_true(reach_motion_value(&model->top_bar_push_toggle) == 1.0f,
                "restoring moving windows presents the toggle as enabled");
}

static void test_top_bar_push_toggle_hit_testing(void)
{
    std::unique_ptr<reach_settings_model> model(new reach_settings_model());
    reach_settings_model_init(model.get());
    reach_settings_model_select_page(model.get(), REACH_SETTINGS_PAGE_THEME);
    reach_rect_f32 bounds = {0.0f, 0.0f, 900.0f, 1400.0f};
    reach_settings_layout layout =
        reach_settings_layout_for_bounds(bounds, nullptr, 1.0f, model.get());
    expect_true(layout.top_bar_push_card.y >=
                    layout.top_bar_auto_hide_card.y + layout.top_bar_auto_hide_card.height,
                "push card lies below the auto hide card");
    expect_true(layout.top_bar_push_toggle.width > 0.0f, "push toggle is laid out");

    reach_settings_hit_result hit = reach_settings_hit_test(
        &layout, layout.top_bar_push_toggle.x + layout.top_bar_push_toggle.width * 0.5f,
        layout.top_bar_push_toggle.y + layout.top_bar_push_toggle.height * 0.5f);
    expect_true(hit.type == REACH_SETTINGS_HIT_TOP_BAR_PUSH_TOGGLE, "push toggle is hit-testable");
    hit = reach_settings_hit_test(
        &layout, layout.top_bar_auto_hide_toggle.x + layout.top_bar_auto_hide_toggle.width * 0.5f,
        layout.top_bar_auto_hide_toggle.y + layout.top_bar_auto_hide_toggle.height * 0.5f);
    expect_true(hit.type == REACH_SETTINGS_HIT_TOP_BAR_AUTO_HIDE_TOGGLE,
                "auto hide toggle still hit-tests");
}

static void test_dock_auto_hide_preference(void)
{
    std::unique_ptr<reach_settings_model> model(new reach_settings_model());
    reach_settings_model_init(model.get());

    expect_true(reach_settings_model_dock_auto_hide(model.get()) == 1,
                "dock auto hide defaults to on");
    expect_true(reach_motion_value(&model->dock_auto_hide_toggle) == 1.0f,
                "dock auto hide toggle starts enabled");
    expect_true(reach_settings_model_toggle_dock_auto_hide(model.get()),
                "dock auto hide can toggle");
    expect_true(reach_settings_model_dock_auto_hide(model.get()) == 0,
                "dock auto hide toggles off");
    expect_true(model->dock_auto_hide_toggle.to == 0.0f, "fixed dock presents the toggle off");
    reach_settings_model_set_dock_auto_hide(model.get(), 1);
    expect_true(reach_settings_model_dock_auto_hide(model.get()) == 1 &&
                    reach_motion_value(&model->dock_auto_hide_toggle) == 1.0f,
                "dock auto hide can be set from config");

    reach_settings_model_select_page(model.get(), REACH_SETTINGS_PAGE_THEME);
    reach_rect_f32 bounds = {0.0f, 0.0f, 900.0f, 2400.0f};
    reach_settings_layout layout =
        reach_settings_layout_for_bounds(bounds, nullptr, 1.0f, model.get());
    expect_true(layout.dock_auto_hide_toggle.width > 0.0f,
                "theme page lays out the dock auto hide toggle");
    expect_true(layout.dock_auto_hide_card.y >=
                    layout.dock_size.card.y + layout.dock_size.card.height,
                "dock auto hide card sits below the dock size slider");
    reach_settings_hit_result hit = reach_settings_hit_test(
        &layout, layout.dock_auto_hide_card.x + layout.dock_auto_hide_card.width * 0.5f,
        layout.dock_auto_hide_card.y + layout.dock_auto_hide_card.height * 0.5f);
    expect_true(hit.type == REACH_SETTINGS_HIT_DOCK_AUTO_HIDE_TOGGLE,
                "dock auto hide card hit-tests as its toggle");
}
static void test_desktop_icons_toggle_on_display_page(void)
{
    std::unique_ptr<reach_settings_model> model(new reach_settings_model());
    reach_settings_model_init(model.get());
    const reach_rect_f32 bounds = {0.0f, 0.0f, 900.0f, 640.0f};
    reach_settings_model_select_page(model.get(), REACH_SETTINGS_PAGE_THEME);
    reach_settings_layout layout =
        reach_settings_layout_for_bounds(bounds, nullptr, 1.0f, model.get());
    expect_true(layout.desktop_icons_card.width == 0.0f, "theme page has no desktop icons toggle");

    reach_settings_model_select_page(model.get(), REACH_SETTINGS_PAGE_DISPLAY);
    for (int32_t enabled = 0; enabled < 2; ++enabled)
    {
        reach_config_night_light_schedule schedule = model->night_light_schedule;
        schedule.enabled = enabled;
        reach_settings_model_set_night_light_schedule(model.get(), &schedule, 0);
        layout = reach_settings_layout_for_bounds(bounds, nullptr, 1.0f, model.get());
        const reach_rect_f32 card = layout.desktop_icons_card;
        expect_true(card.width > 0.0f &&
                        card.y >= layout.night_light_card.y + layout.night_light_card.height,
                    "display page lays out desktop icons below the night light card");
        const reach_settings_hit_result hit = reach_settings_hit_test(
            &layout, card.x + card.width * 0.5f, card.y + card.height * 0.5f);
        expect_true(hit.type == REACH_SETTINGS_HIT_DESKTOP_ICONS_TOGGLE,
                    "desktop icons card hit-tests as its toggle");
    }

    const reach_rect_f32 smallest = {0.0f, 0.0f, 520.0f, 360.0f};
    layout = reach_settings_layout_for_bounds(smallest, nullptr, 1.0f, model.get());
    expect_true(layout.desktop_icons_card.y + layout.desktop_icons_card.height <= smallest.height,
                "desktop icons card fits in the smallest window with the schedule open");
}

static void test_display_scrollbar_hit_testing(void)
{
    std::unique_ptr<reach_settings_model> model(new reach_settings_model());
    reach_settings_model_init(model.get());
    reach_settings_model_select_page(model.get(), REACH_SETTINGS_PAGE_THEME);
    reach_rect_f32 bounds = {0.0f, 0.0f, 900.0f, 380.0f};
    reach_settings_layout layout =
        reach_settings_layout_for_bounds(bounds, nullptr, 1.0f, model.get());
    expect_true(layout.theme_scrollbar_thumb.height > 0.0f,
                "overflowing display page lays out a scrollbar thumb");

    reach_settings_hit_result hit = reach_settings_hit_test(
        &layout, layout.theme_scrollbar_thumb.x + 1.0f, layout.theme_scrollbar_thumb.y + 1.0f);
    expect_true(hit.type == REACH_SETTINGS_HIT_THEME_SCROLLBAR_THUMB,
                "display scrollbar thumb is hit-testable");

    hit = reach_settings_hit_test(&layout, layout.theme_scrollbar_track.x + 1.0f,
                                  layout.theme_scrollbar_track.y +
                                      layout.theme_scrollbar_track.height - 1.0f);
    expect_true(hit.type == REACH_SETTINGS_HIT_THEME_SCROLLBAR_TRACK,
                "display scrollbar track is hit-testable");

    (void)reach_scroll_view_pointer_down(&model->theme_scroll,
                                         layout.theme_scrollbar_thumb.x + 1.0f,
                                         layout.theme_scrollbar_thumb.y + 1.0f, 0.0);
    (void)reach_scroll_view_pointer_move(&model->theme_scroll,
                                         layout.theme_scrollbar_thumb.y + 21.0f, 0.0);
    expect_true(reach_scroll_view_position(&model->theme_scroll) > 0.0f,
                "dragging the display thumb scrolls");
}

static void test_bluetooth_radio_stops_scan(void)
{
    std::unique_ptr<reach_settings_model> model(new reach_settings_model());
    reach_settings_model_init(model.get());
    model->bluetooth.scanning = 1;
    reach_settings_model_set_bluetooth_status(model.get(), REACH_BLUETOOTH_SESSION_STATUS_SCANNING,
                                              nullptr);

    reach_bluetooth_state state = {};
    state.available = 1;
    reach_settings_model_set_bluetooth_radio(model.get(), state);
    expect_true(!model->bluetooth.scanning, "turning Bluetooth off stops scanning");
    expect_true(model->bluetooth.status == REACH_BLUETOOTH_SESSION_STATUS_IDLE,
                "turning Bluetooth off clears the scan loader");
}

static void test_installed_apps_loader(void)
{
    std::unique_ptr<reach_settings_model> model(new reach_settings_model());
    reach_settings_model_init(model.get());

    reach_settings_model_set_installed_apps_busy(model.get(), 1);
    expect_true(model->installed_apps_loader.width.repeating &&
                    reach_motion_value_at(&model->installed_apps_loader.width,
                                          model->installed_apps_loader.width.started_seconds) ==
                        REACH_LOADER_MINIMUM_WIDTH_RATIO,
                "Applications loading resets periodic intent to minimum width");
    reach_settings_model_set_installed_apps_busy(model.get(), 0);
    expect_true(!model->installed_apps_busy, "completed loading retires semantic visibility");
}

static void test_radio_toggle_animations(void)
{
    std::unique_ptr<reach_settings_model> model(new reach_settings_model());
    reach_settings_model_init(model.get());

    reach_wifi_snapshot wifi_snapshot = {};
    wifi_snapshot.radio = REACH_WIFI_RADIO_ON;
    reach_settings_model_apply_wifi_snapshot(model.get(), &wifi_snapshot);
    expect_true(reach_settings_model_toggle_wifi_radio(model.get()), "Wi-Fi radio can toggle");
    float wifi_position = reach_motion_value_at(&model->wifi_radio_toggle,
                                                model->wifi_radio_toggle.started_seconds + 0.09);
    expect_true(wifi_position > 0.0f && wifi_position < 1.0f,
                "Wi-Fi radio toggle animates between states");

    reach_bluetooth_state bluetooth_state = {};
    bluetooth_state.available = 1;
    bluetooth_state.enabled = 1;
    reach_settings_model_set_bluetooth_radio(model.get(), bluetooth_state);
    expect_true(reach_settings_model_toggle_bluetooth_radio(model.get()),
                "Bluetooth radio can toggle");
    float bluetooth_position = reach_motion_value_at(
        &model->bluetooth_radio_toggle, model->bluetooth_radio_toggle.started_seconds + 0.09);
    expect_true(bluetooth_position > 0.0f && bluetooth_position < 1.0f,
                "Bluetooth radio toggle animates between states");
}

static void render_settings_page(reach_settings_model *model, reach_rect_f32 bounds, float dpi,
                                 const char *message)
{
    reach_settings_layout layout = reach_settings_layout_for_bounds(
        bounds, reach_theme_for_mode(REACH_THEME_MODE_DARK), dpi, model);
    reach_settings_render_input input = {};
    input.theme = reach_theme_for_mode(REACH_THEME_MODE_DARK);
    input.model = model;
    input.layout = &layout;
    input.dpi_scale = dpi;
    input.text_alignment_leading = REACH_TEXT_ALIGNMENT_LEADING;
    input.retained_supported = 1;
    reach_render_command_buffer_storage commands;
    reach_render_command_buffer_clear(commands.get());
    reach_result result = reach_settings_build_render_commands(&input, commands.get());
    expect_true(result == REACH_OK && commands->group_count <= REACH_MAX_RENDER_GROUPS &&
                    commands->count <= REACH_MAX_RENDER_COMMANDS &&
                    reach_render_command_buffer_validate_groups(commands.get()) == REACH_OK,
                message);
}

static void render_settings_press(reach_settings_model *model, reach_rect_f32 bounds, float dpi,
                                  uint64_t target, size_t feedback_index, int32_t timed)
{
    reach_pressable_feedback_style feedback = {};
    feedback.motion = &model->button_press_feedback;
    feedback.pressed_value = 1.0f;
    reach_pressable_result result = {};
    const char *message = "a pressed Settings button renders within the render budget";
    reach_pressable_press(&model->button_pressable, REACH_POINTER_BUTTON_PRIMARY, target,
                          feedback_index, &feedback, &result);
    render_settings_page(model, bounds, dpi, message);
    reach_pressable_release(&model->button_pressable, REACH_POINTER_BUTTON_PRIMARY,
                            REACH_PRESSABLE_TARGET_NONE, &feedback, &result);
    for (int step = 0; step < (timed ? 8 : 1); ++step)
    {
        render_settings_page(model, bounds, dpi, message);
        if (timed)
            reach_test_motion_clock_advance(0.01);
    }
    reach_pressable_press(&model->button_pressable, REACH_POINTER_BUTTON_PRIMARY, target,
                          feedback_index, &feedback, &result);
    render_settings_page(model, bounds, dpi, message);
    reach_pressable_release(&model->button_pressable, REACH_POINTER_BUTTON_PRIMARY,
                            REACH_PRESSABLE_TARGET_NONE, &feedback, &result);
    render_settings_page(model, bounds, dpi, message);
    reach_pressable_settle_feedback(&model->button_pressable, &feedback);
}

static void test_pressed_buttons_render_worst_case(void)
{
    std::unique_ptr<reach_settings_model> model(new reach_settings_model());
    reach_settings_model_init(model.get());

    std::unique_ptr<reach_installed_app_list> apps(new reach_installed_app_list());
    apps->count = REACH_INSTALLED_APP_MAX_ENTRIES;
    for (size_t index = 0; index < apps->count; ++index)
    {
        for (size_t at = 0; at < REACH_INSTALLED_APP_NAME_CAPACITY - 1; ++at)
        {
            apps->entries[index].display_name[at] = (uint16_t)('a' + (index + at) % 26);
            apps->entries[index].publisher[at] = (uint16_t)('a' + (index * 7 + at) % 26);
        }
        apps->entries[index].can_open = 1;
        apps->entries[index].can_uninstall = 1;
        apps->entries[index].can_manage = 1;
    }
    reach_settings_model_apply_installed_apps(model.get(), apps.get());

    std::unique_ptr<reach_windows_update_list> updates(
        new reach_windows_update_list(sample_updates(REACH_WINDOWS_UPDATE_MAX_UPDATES)));
    reach_settings_model_apply_update_scan(model.get(), updates.get(), 0);

    const float dpis[] = {1.0f, 1.25f, 1.5f, 2.0f};
    const reach_rect_f32 windows[] = {{0.0f, 0.0f, 1280.0f, 800.0f}, {0.0f, 0.0f, 420.0f, 300.0f}};
    for (float dpi : dpis)
    {
        for (reach_rect_f32 bounds : windows)
        {
            for (int page = REACH_SETTINGS_PAGE_WIFI; page <= REACH_SETTINGS_PAGE_APPLICATIONS;
                 ++page)
            {
                reach_settings_model_select_page(model.get(), (reach_settings_page)page);
                for (int hit = REACH_SETTINGS_HIT_NAV_ITEM;
                     hit <= REACH_SETTINGS_HIT_DIAGNOSTICS_OPEN; ++hit)
                {
                    if (hit == REACH_SETTINGS_HIT_APPLICATION_UNINSTALL)
                        continue;
                    render_settings_press(model.get(), bounds, dpi, (uint64_t)hit, (size_t)hit, 0);
                }
                const int timed_hits[] = {
                    REACH_SETTINGS_HIT_WIFI_SCAN,        REACH_SETTINGS_HIT_BLUETOOTH_SCAN,
                    REACH_SETTINGS_HIT_ACCOUNT_PASSWORD, REACH_SETTINGS_HIT_STARTUP_TOGGLE,
                    REACH_SETTINGS_HIT_POWER_APPLY,      REACH_SETTINGS_HIT_THEME_REACH,
                    REACH_SETTINGS_HIT_UPDATE_REFRESH,   REACH_SETTINGS_HIT_APPLICATION_UNINSTALL};
                int timed_hit = timed_hits[page];
                if (timed_hit != REACH_SETTINGS_HIT_APPLICATION_UNINSTALL)
                    render_settings_press(model.get(), bounds, dpi, (uint64_t)timed_hit,
                                          (size_t)timed_hit, 1);
                for (size_t index : {(size_t)0, apps->count - 1})
                {
                    uint64_t target =
                        ((uint64_t)REACH_SETTINGS_HIT_APPLICATION_UNINSTALL << 32) | index;
                    render_settings_press(model.get(), bounds, dpi, target, (size_t)target,
                                          timed_hit == REACH_SETTINGS_HIT_APPLICATION_UNINSTALL &&
                                              index == 0);
                }
            }
        }
    }
}

static void test_power_snapshot_keeps_unapplied_edits(void)
{
    std::unique_ptr<reach_settings_model> model(new reach_settings_model());
    reach_settings_model_init(model.get());
    std::unique_ptr<reach_config_snapshot> snapshot(new reach_config_snapshot());
    snapshot->power_screen_off_minutes = 10;
    snapshot->power_sleep_minutes = 30;
    snapshot->power_sleep_wait_apps = 1;

    expect_true(reach_settings_model_apply_power_snapshot(model.get(), snapshot.get()),
                "a clean power page takes the saved values");
    expect_true(reach_settings_model_power_minutes(model.get(), REACH_SETTINGS_POWER_TIMER_SLEEP) ==
                    30,
                "saved sleep minutes are shown");
    expect_true(!reach_settings_model_power_dirty(model.get()),
                "values loaded from the config count as applied");

    reach_settings_model_set_power_minutes(model.get(), REACH_SETTINGS_POWER_TIMER_SLEEP, 45);
    snapshot->power_sleep_minutes = 60;
    expect_true(!reach_settings_model_apply_power_snapshot(model.get(), snapshot.get()),
                "a power page with unapplied edits is left alone");
    expect_true(reach_settings_model_power_minutes(model.get(), REACH_SETTINGS_POWER_TIMER_SLEEP) ==
                    45,
                "the unapplied edit survives a refresh");
    expect_true(reach_settings_model_power_dirty(model.get()), "the edit is still unapplied");
}

int main(void)
{
    test_power_snapshot_keeps_unapplied_edits();
    test_policy();
    test_required_security_maintenance_classifications();
    test_navigation_pages();
    test_model_and_interaction();
    test_scroll_and_operation_states();
    test_multiple_update_results();
    test_power_timers();
    test_power_apply_tracking();
    test_power_custom_textbox();
    test_power_wait_apps_toggle();
    test_account_model_and_layout();
    test_display_theme_preferences();
    test_segmented_control_choice_counts();
    test_account_password_form();
    test_button_press_feedback();
    test_top_bar_preferences();
    test_top_bar_push_toggle_hit_testing();
    test_dock_auto_hide_preference();
    test_desktop_icons_toggle_on_display_page();
    test_display_scrollbar_hit_testing();
    test_bluetooth_radio_stops_scan();
    test_installed_apps_loader();
    test_radio_toggle_animations();
    test_pressed_buttons_render_worst_case();
    return failures == 0 ? 0 : 1;
}
