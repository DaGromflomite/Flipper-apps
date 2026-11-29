// Methods for IR transmission

#include "quac.h"
#include "action_i.h"
#include "action_ir_utils.h"

void action_ir_tx_index(
    void* context,
    const FuriString* action_path,
    uint32_t index,
    FuriString* error) {
    UNUSED(error);
    App* app = context;
    const char* file_name = furi_string_get_cstr(action_path);
    InfraredSignal* signal = infrared_utils_signal_alloc();

    FlipperFormat* fff_data_file = flipper_format_file_alloc(app->storage);
    FuriString* temp_str;
    temp_str = furi_string_alloc();
    // uint32_t temp_data32;

    // https://developer.flipper.net/flipperzero/doxygen/infrared_file_format.html
    do {
        if(!flipper_format_file_open_existing(fff_data_file, file_name)) {
            ACTION_SET_ERROR("IR: Error opening %s", file_name);
            break;
        }
        if(!infrared_utils_read_signal_at_index(fff_data_file, index, signal, temp_str)) {
            ACTION_SET_ERROR("IR: Failed to read from file");
            break;
        }

        if(app->settings.ir_use_ext_module) action_ir_power_otg(true);

        if(signal->is_raw) {
            // raw
            FURI_LOG_I(
                TAG,
                "IR: Sending (%s) type=raw => %d timings, %lu Hz, %f",
                file_name,
                signal->payload.raw.timings_size,
                signal->payload.raw.frequency,
                (double)signal->payload.raw.duty_cycle);

            infrared_send_raw_ext(
                signal->payload.raw.timings,
                signal->payload.raw.timings_size,
                true,
                signal->payload.raw.frequency,
                signal->payload.raw.duty_cycle);

            FURI_LOG_I(TAG, "IR: Send complete");
        } else {
            //parsed
            FURI_LOG_I(
                TAG,
                "IR: Sending (%s) type=parsed => %s %lu %lu",
                file_name,
                infrared_get_protocol_name(signal->payload.message.protocol),
                signal->payload.message.address,
                signal->payload.message.command);

            infrared_send(&signal->payload.message, 1);

            FURI_LOG_I(TAG, "IR: Send complete");
        }

        if(app->settings.ir_use_ext_module) action_ir_power_otg(false);
    } while(false);

    furi_string_free(temp_str);
    if(!flipper_format_file_close(fff_data_file)) {
        FURI_LOG_E(TAG, "IR: Failed to close file");
    }
    flipper_format_free(fff_data_file);
    infrared_utils_signal_free(signal);
}

void action_ir_power_otg(bool enable) {
    FuriHalInfraredTxPin tx_pin_detected = furi_hal_infrared_detect_tx_output();
    furi_hal_infrared_set_tx_output(tx_pin_detected);

    if(tx_pin_detected == FuriHalInfraredTxPinInternal) return;

    if(enable) {
        if(!furi_hal_power_is_otg_enabled()) {
            furi_hal_power_enable_otg();
        }
    } else {
        if(furi_hal_power_is_otg_enabled()) {
            furi_hal_power_disable_otg();
        }
    }
}

// Backwards-compatible single-shot: transmit the first command in the file.
void action_ir_tx(void* context, const FuriString* action_path, FuriString* error) {
    action_ir_tx_index(context, action_path, 0, error);
}

// Count the number of named commands (buttons) in an .ir file.
size_t action_ir_count_signals(void* context, const FuriString* action_path) {
    App* app = context;
    FlipperFormat* ff = flipper_format_file_alloc(app->storage);
    InfraredSignal* signal = infrared_utils_signal_alloc();
    FuriString* name = furi_string_alloc();
    size_t count = 0;
    if(flipper_format_file_open_existing(ff, furi_string_get_cstr(action_path))) {
        // read_signal_at_index reads the header from the current position (no rewind),
        // so we must rewind before each indexed read or it stops after the first.
        while(count < 512) {
            flipper_format_rewind(ff);
            if(!infrared_utils_read_signal_at_index(ff, count, signal, name)) break;
            count++;
        }
    }
    flipper_format_file_close(ff);
    furi_string_free(name);
    flipper_format_free(ff);
    infrared_utils_signal_free(signal);
    return count;
}

// Allocate an array of command-name FuriStrings for every button in the file.
// Caller frees via action_ir_free_names(). Returns the number of commands.
size_t action_ir_load_names(void* context, const FuriString* action_path, FuriString*** out_names) {
    App* app = context;
    *out_names = NULL;

    size_t count = action_ir_count_signals(context, action_path);
    if(count == 0) return 0;

    FuriString** names = malloc(sizeof(FuriString*) * count);
    for(size_t i = 0; i < count; i++) names[i] = furi_string_alloc();

    FlipperFormat* ff = flipper_format_file_alloc(app->storage);
    InfraredSignal* signal = infrared_utils_signal_alloc();
    FuriString* name = furi_string_alloc();
    if(flipper_format_file_open_existing(ff, furi_string_get_cstr(action_path))) {
        for(size_t i = 0; i < count; i++) {
            flipper_format_rewind(ff); // header is read from current pos; rewind each time
            if(infrared_utils_read_signal_at_index(ff, i, signal, name)) {
                furi_string_set(names[i], name);
            } else {
                furi_string_set_str(names[i], "?");
            }
        }
    }
    flipper_format_file_close(ff);
    furi_string_free(name);
    flipper_format_free(ff);
    infrared_utils_signal_free(signal);

    *out_names = names;
    return count;
}

void action_ir_free_names(FuriString** names, size_t count) {
    if(!names) return;
    for(size_t i = 0; i < count; i++) {
        if(names[i]) furi_string_free(names[i]);
    }
    free(names);
}
