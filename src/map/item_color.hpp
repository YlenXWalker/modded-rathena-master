// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder
//
// Item and enchant grade color databases and client synchronization.

#ifndef ITEM_COLOR_HPP
#define ITEM_COLOR_HPP

#include <string>

#include <common/cbasetypes.hpp>

class map_session_data;

void do_init_item_color();
void do_final_item_color();
bool do_reload_item_color();

/// Set a legacy name-based color until the next successful reload.
bool item_color_set( const std::string& name, uint32 color );

/// Send the current color table, including an empty table when appropriate.
void clif_item_color_list( map_session_data* sd );
void clif_item_color_list_all();

#endif /* ITEM_COLOR_HPP */
