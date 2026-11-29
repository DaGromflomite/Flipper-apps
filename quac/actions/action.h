#pragma once

#define EMPTY_ACTION_INDEX -1

struct Item;

/** Transmits the selected item
 * 
 * @param   context     The App
 * @param   item        Selected item to transmit
 * @param   error       Error message if unsuccessful
*/
void action_tx(void* context, Item* item, FuriString* error);

/** Resolve a Quac link (.ql) file to the real target path it points at. */
void action_ql_resolve(
    void* context,
    const FuriString* action_path,
    FuriString* new_path,
    FuriString* error);

/** Transmit the (first) signal in an .ir file. */
void action_ir_tx(void* context, const FuriString* action_path, FuriString* error);

/** Transmit the command at `index` within an .ir file. */
void action_ir_tx_index(
    void* context,
    const FuriString* action_path,
    uint32_t index,
    FuriString* error);

/** Number of named commands (buttons) in an .ir file. */
size_t action_ir_count_signals(void* context, const FuriString* action_path);

/** Allocate an array of command-name FuriStrings for every button in an .ir file.
 * Caller frees with action_ir_free_names(). Returns the command count. */
size_t action_ir_load_names(void* context, const FuriString* action_path, FuriString*** out_names);

/** Free the array returned by action_ir_load_names(). */
void action_ir_free_names(FuriString** names, size_t count);
