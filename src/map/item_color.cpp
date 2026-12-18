// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder
//
// Loads item and enchant grade color data and sends snapshots to WARP clients.

#include "item_color.hpp"

#include <algorithm>
#include <array>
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

struct s_grade_color_entry {
	uint32 grade;
	std::string label;
	uint32 color;
};

using name_color_table = std::map<std::string, uint32>;
using color_packets = std::array<std::vector<uint8>, 2>;

std::vector<s_item_color_entry> item_colors;
std::vector<s_grade_color_entry> grade_colors;
name_color_table runtime_colors;
color_packets packets;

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

class EnchantGradeColorDatabase : public YamlDatabase{
public:
	EnchantGradeColorDatabase() : YamlDatabase( "ENCHANTGRADE_COLOR_DB", 1 ){
	}

	std::vector<s_grade_color_entry> entries;

	void clear() override{
		this->entries.clear();
	}

	const std::string getDefaultLocation() override{
		return std::string( db_path ) + "/enchantgrade_color_db.yml";
	}

	uint64 parseBodyNode( const ryml::NodeRef& node ) override{
		s_grade_color_entry entry{};
		if( !this->asUInt32( node, "Grade", entry.grade ) ||
			!this->asString( node, "Label", entry.label ) ){
			return 0;
		}
		if( entry.grade < 1 || entry.grade > 255 ){
			this->invalidWarning( node, "Grade must be between 1 and 255.\n" );
			return 0;
		}
		constexpr std::size_t max_label = name_capacity - grade_prefix.size() - 3 - 1 - 1;
		if( entry.label.empty() || entry.label.size() > max_label || entry.label.find_first_of( "[]\r\n" ) != std::string::npos ||
			entry.label.find( '\0' ) != std::string::npos ){
			this->invalidWarning( node, "Label must be 1 to %zu bytes, without brackets, newlines or NUL.\n", max_label );
			return 0;
		}

		std::string color;
		if( !this->asString( node, "Color", color ) ){
			return 0;
		}
		if( !parse_color( color, true, entry.color ) ){
			this->invalidWarning( node, "Color must be an RGB value from 0 to 0xFFFFFF.\n" );
			return 0;
		}

		const auto existing = std::find_if( this->entries.begin(), this->entries.end(),
			[&entry]( const s_grade_color_entry& other ){ return other.grade == entry.grade; } );
		if( existing != this->entries.end() ){
			*existing = std::move( entry );
		}else{
			this->entries.push_back( std::move( entry ) );
		}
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

/// Legacy entries carry exact names. ICL2 adds typed item IDs and numeric grades.
bool build_packet( const std::vector<s_item_color_entry>& items, const std::vector<s_grade_color_entry>& grades,
	const name_color_table& overrides, bool include_grades, std::vector<uint8>& packet ){
	name_color_table names;
	std::size_t id_count = 0;
	const std::size_t grade_count = include_grades ? grades.size() : 0;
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
	if( include_grades ){
		for( const auto& entry : grades ){
			names[std::string( grade_prefix ) + std::to_string( entry.grade ) + '_' + entry.label] = entry.color;
		}
	}

	// The client can store one name-table entry for each legacy and typed grade record.
	if( names.size() + grade_count > name_table_capacity || id_count > id_table_capacity ){
		ShowWarning( "Item color table exceeds the WARP slot limits (%zu name entries, %zu item IDs).\n",
			name_table_capacity, id_table_capacity );
		return false;
	}
	const std::size_t record_count = id_count + grade_count;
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
		if( include_grades ){
			for( const auto& entry : grades ){
				append_long( packet, 1 ); // Grade kind, flags and reserved bytes
				append_long( packet, entry.grade );
				append_long( packet, entry.color );
			}
		}
	}
	return true;
}

bool build_packets( const std::vector<s_item_color_entry>& items, const std::vector<s_grade_color_entry>& grades,
	const name_color_table& overrides, color_packets& candidate ){
	return build_packet( items, grades, overrides, false, candidate[0] ) &&
		build_packet( items, grades, overrides, true, candidate[1] );
}

} // namespace

void do_init_item_color(){
	if( !do_reload_item_color() ){
		ShowWarning( "Item colors are unavailable until both color databases load successfully.\n" );
	}
}

void do_final_item_color(){
	item_colors.clear();
	grade_colors.clear();
	runtime_colors.clear();
	packets = {};
}

bool do_reload_item_color(){
	ItemColorDatabase item_db_candidate;
	EnchantGradeColorDatabase grade_db_candidate;
	color_packets candidate;
	if( !item_db_candidate.load() || !grade_db_candidate.load() ||
		!build_packets( item_db_candidate.entries, grade_db_candidate.entries, {}, candidate ) ){
		return false;
	}

	item_colors = std::move( item_db_candidate.entries );
	grade_colors = std::move( grade_db_candidate.entries );
	runtime_colors.clear();
	packets = std::move( candidate );
	return true;
}

bool item_color_set( const std::string& name, uint32 color ){
	if( !PACKETVER_SUPPORTS_COMMUNITY_PACKETS || !battle_config.feature_custom_item_color_packet ||
		!is_legacy_name( name ) || color > rgb_max || packets[0].empty() ){
		return false;
	}
	const auto existing = runtime_colors.find( name );
	if( existing != runtime_colors.end() && existing->second == color ){
		return true;
	}

	name_color_table overrides = runtime_colors;
	overrides[name] = color;
	color_packets candidate;
	if( !build_packets( item_colors, grade_colors, overrides, candidate ) ){
		return false;
	}
	runtime_colors = std::move( overrides );
	packets = std::move( candidate );
	clif_item_color_list_all();
	return true;
}

void clif_item_color_list( map_session_data* sd ){
	if( !PACKETVER_SUPPORTS_COMMUNITY_PACKETS || sd == nullptr || !battle_config.feature_custom_item_color_packet ){
		return;
	}
	const auto& packet = packets[battle_config.feature_custom_grade_color_packet != 0];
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
