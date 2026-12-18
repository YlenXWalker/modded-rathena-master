// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder
//
// Loads item and enchant grade color data and sends snapshots to WARP clients.

#include "item_color.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <map>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <common/database.hpp>
#include <common/showmsg.hpp>

#include "battle.hpp"
#include "clif.hpp"
#include "itemdb.hpp"
#include "map.hpp"
#include "pc.hpp"

namespace {

// Match the WARP ICOL receiver and its reserved dynamic title entries.
constexpr std::size_t packet_capacity = 4092;
constexpr std::size_t name_capacity = 128;
constexpr std::size_t name_table_capacity = 224;
constexpr std::size_t id_table_capacity = 256;
constexpr uint32 rgb_max = 0x00FFFFFF;
constexpr std::string_view grade_prefix = "_GRADE_";

struct s_item_color_entry {
	uint32 id;
	std::string name;
	uint32 color;
};

using name_color_table = std::map<std::string, uint32>;

std::vector<s_item_color_entry> item_colors;
name_color_table runtime_colors;
std::vector<uint8> packet;

bool is_legacy_name( std::string_view name ){
	return !name.empty() && name.size() < name_capacity && name.find( '\0' ) == std::string_view::npos &&
		name.substr( 0, grade_prefix.size() ) != grade_prefix;
}

bool parse_color( std::string_view text, bool legacy_hex, uint32& color ){
	int base = 10;
	if( text.substr( 0, 2 ) == "0x" || text.substr( 0, 2 ) == "0X" ){
		text.remove_prefix( 2 );
		base = 16;
	}else if( legacy_hex && text.find_first_of( "abcdefABCDEF" ) != std::string_view::npos ){
		base = 16;
	}

	if( text.empty() ){
		return false;
	}

	const char* end = text.data() + text.size();
	const auto result = std::from_chars( text.data(), end, color, base );
	return result.ec == std::errc{} && result.ptr == end && color <= rgb_max;
}

class ItemColorDatabase : public YamlDatabase{
public:
	ItemColorDatabase() : YamlDatabase( "ITEM_COLOR_DB", 2, 1 ){
	}

	std::vector<s_item_color_entry> entries;

	void clear() override{
		this->entries.clear();
	}

	const std::string getDefaultLocation() override{
		return std::string( db_path ) + "/item_color_db.yml";
	}

	uint64 parseBodyNode( const ryml::NodeRef& node ) override{
		s_item_color_entry entry{};
		const bool has_id = this->nodeExists( node, "ItemId" ) || this->nodeExists( node, "ItemID" );
		const bool has_name = this->nodeExists( node, "ItemName" ) || this->nodeExists( node, "Item" );

		if( has_id ){
			const char* key = this->nodeExists( node, "ItemId" ) ? "ItemId" : "ItemID";
			if( !this->asUInt32( node, key, entry.id ) ){
				return 0;
			}
			if( entry.id == 0 || item_db.find( entry.id ) == nullptr ){
				this->invalidWarning( node, "Unknown item ID %u.\n", entry.id );
				return 0;
			}
		}
		if( has_name ){
			const char* key = this->nodeExists( node, "ItemName" ) ? "ItemName" : "Item";
			if( !this->asString( node, key, entry.name ) ){
				return 0;
			}
			if( !is_legacy_name( entry.name ) ){
				this->invalidWarning( node, "ItemName must be 1 to %zu bytes, without NUL or the reserved _GRADE_ prefix.\n", name_capacity - 1 );
				return 0;
			}
		}else if( !has_id ){
			this->invalidWarning( node, "An item color requires ItemId or ItemName.\n" );
			return 0;
		}

		std::string color;
		if( !this->asString( node, "Color", color ) ){
			return 0;
		}
		if( !parse_color( color, false, entry.color ) ){
			this->invalidWarning( node, "Color must be an RGB value from 0 to 0xFFFFFF.\n" );
			return 0;
		}

		if( has_id ){
			const auto existing = std::find_if( this->entries.begin(), this->entries.end(),
				[&entry]( const s_item_color_entry& other ){ return other.id == entry.id; } );
			if( existing != this->entries.end() ){
				// Keep the last occurrence last for legacy name overrides too.
				this->entries.erase( existing );
			}
		}
		this->entries.push_back( std::move( entry ) );
		return 1;
	}

protected:
	bool strictLoading() const override{
		return true;
	}
};

void append_word( std::vector<uint8>& packet, uint16 value ){
	packet.push_back( static_cast<uint8>( value ) );
	packet.push_back( static_cast<uint8>( value >> 8 ) );
}

void append_long( std::vector<uint8>& packet, uint32 value ){
	append_word( packet, static_cast<uint16>( value ) );
	append_word( packet, static_cast<uint16>( value >> 16 ) );
}

/// Legacy entries carry exact names. ICL2 adds typed item IDs.
bool build_packet( const std::vector<s_item_color_entry>& items,
	const name_color_table& overrides, std::vector<uint8>& packet ){
	name_color_table names;
	std::size_t id_count = 0;
	for( const auto& entry : items ){
		if( !entry.name.empty() ){
			names[entry.name] = entry.color;
		}
		if( entry.id != 0 ){
			id_count++;
		}
	}
	for( const auto& entry : overrides ){
		names[entry.first] = entry.second;
	}
	if( names.size() > name_table_capacity || id_count > id_table_capacity ){
		ShowWarning( "Item color table exceeds the WARP slot limits (%zu name entries, %zu item IDs).\n",
			name_table_capacity, id_table_capacity );
		return false;
	}
	const std::size_t record_count = id_count;
	std::size_t length = sizeof( PACKET_ZC_ITEM_COLOR_LIST );
	for( const auto& entry : names ){
		length += sizeof( uint16 ) + entry.first.size() + 1 + sizeof( uint32 );
	}
	if( record_count != 0 ){
		length += 12 + record_count * 12;
	}
	if( length > packet_capacity ){
		ShowWarning( "Item color packet is %zu bytes, above the WARP limit of %zu.\n", length, packet_capacity );
		return false;
	}

	packet.clear();
	packet.reserve( length );
	append_word( packet, HEADER_ZC_ITEM_COLOR_LIST );
	append_word( packet, static_cast<uint16>( length ) );
	append_long( packet, static_cast<uint32>( names.size() ) );
	for( const auto& entry : names ){
		append_word( packet, static_cast<uint16>( entry.first.size() + 1 ) );
		packet.insert( packet.end(), entry.first.begin(), entry.first.end() );
		packet.push_back( 0 );
		append_long( packet, entry.second );
	}
	if( record_count != 0 ){
		append_long( packet, 0x324C4349 ); // ICL2
		append_word( packet, 2 ); // Version
		append_word( packet, 12 ); // Record width
		append_long( packet, static_cast<uint32>( record_count ) );
		for( const auto& entry : items ){
			if( entry.id != 0 ){
				append_long( packet, 0 ); // Item kind, flags and reserved bytes
				append_long( packet, entry.id );
				append_long( packet, entry.color );
			}
		}
	}
	return true;
}

} // namespace

void do_init_item_color(){
	if( !do_reload_item_color() ){
		ShowWarning( "Item colors are unavailable until the color database loads successfully.\n" );
	}
}

void do_final_item_color(){
	item_colors.clear();
	runtime_colors.clear();
	packet.clear();
}

bool do_reload_item_color(){
	ItemColorDatabase item_db_candidate;
	std::vector<uint8> candidate;
	if( !item_db_candidate.load() || !build_packet( item_db_candidate.entries, {}, candidate ) ){
		return false;
	}

	item_colors = std::move( item_db_candidate.entries );
	runtime_colors.clear();
	packet = std::move( candidate );
	return true;
}

bool item_color_set( const std::string& name, uint32 color ){
	if( !PACKETVER_SUPPORTS_COMMUNITY_PACKETS || !battle_config.feature_custom_item_color_packet ||
		!is_legacy_name( name ) || color > rgb_max || packet.empty() ){
		return false;
	}
	const auto existing = runtime_colors.find( name );
	if( existing != runtime_colors.end() && existing->second == color ){
		return true;
	}

	name_color_table overrides = runtime_colors;
	overrides[name] = color;
	std::vector<uint8> candidate;
	if( !build_packet( item_colors, overrides, candidate ) ){
		return false;
	}
	runtime_colors = std::move( overrides );
	packet = std::move( candidate );
	clif_item_color_list_all();
	return true;
}

void clif_item_color_list( map_session_data* sd ){
	if( !PACKETVER_SUPPORTS_COMMUNITY_PACKETS || sd == nullptr || !battle_config.feature_custom_item_color_packet ){
		return;
	}
	if( !packet.empty() ){
		clif_send( packet.data(), static_cast<int32>( packet.size() ), sd, SELF );
	}
}

void clif_item_color_list_all(){
	if( !PACKETVER_SUPPORTS_COMMUNITY_PACKETS || !battle_config.feature_custom_item_color_packet ){
		return;
	}
	s_mapiterator* iter = mapit_getallusers();
	for( auto* sd = static_cast<map_session_data*>( mapit_first( iter ) ); mapit_exists( iter );
		sd = static_cast<map_session_data*>( mapit_next( iter ) ) ){
		clif_item_color_list( sd );
	}
	mapit_free( iter );
}
