#pragma once

#include <gui/scene_manager.h>

void scene_action_create_playlist_on_enter(void* context);
bool scene_action_create_playlist_on_event(void* context, SceneManagerEvent event);
void scene_action_create_playlist_on_exit(void* context);
