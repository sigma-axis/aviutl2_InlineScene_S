/*
The MIT License (MIT)

Copyright (c) 2026 sigma-axis

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the “Software”), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED “AS IS”, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
*/

#include <cstdint>
#include <tuple>
#include <string>
using namespace std::string_literals;
using namespace std::string_view_literals;
#include <format>
#include <ranges>

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <module2.h>

#include "string_service.hpp"
#include "logging.hpp"

#include "InlineScene_S.hpp"
#include "InlineScene_Cache.hpp"
#include "Script_Module.hpp"
using namespace InlineScene_S;

#define ANON_NS_B namespace {
#define ANON_NS_E }


ANON_NS_B
////////////////////////////////
// core functionalities.
////////////////////////////////
std::string error_mes(int index, std::string_view const& expected_type)
{
	return std::format("bad argument #{}, type of {} expected.",
		index + 1, expected_type);
}
struct render_param {
	int scene_id;
	bool is_ref;
	bool is_valid;
	int64_t render_id;
	static render_param from_args(::SCRIPT_MODULE_PARAM* param, int offset)
	{
		render_param ret{
			.scene_id = 0,
			.is_ref = false,
			.is_valid = true,
			.render_id = 0,
		};

		if (param->get_param_type(offset) == ::PARAM_TYPE::NUMBER)
			ret.scene_id = param->get_param_int(offset);
		else if (ret.is_valid) { ret.is_valid = false; param->set_error(error_mes(offset, "number"sv).c_str()); }
		if (param->get_param_type(offset + 1) == ::PARAM_TYPE::NUMBER)
			ret.render_id = static_cast<int64_t>(param->get_param_double(offset + 1));
		else if (ret.is_valid) { ret.is_valid = false; param->set_error(error_mes(offset + 1, "number"sv).c_str()); }
		if (param->get_param_type(offset + 2) == ::PARAM_TYPE::BOOLEAN)
			ret.is_ref = param->get_param_boolean(offset + 2);
		else if (ret.is_valid) { ret.is_valid = false; param->set_error(error_mes(offset + 2, "boolean"sv).c_str()); }
		return ret;
	}
};
struct cache_param {
	using cache_mode = Cache::Image::cache_type;
	cache_mode mode;
	int scene_id;
	int64_t render_id;
	bool is_ref;
	bool is_valid;
	static cache_param from_args(::SCRIPT_MODULE_PARAM* param, int offset)
	{
		cache_param ret{
			.mode = cache_mode::Managed,
			.scene_id = 0,
			.render_id = 0,
			.is_ref = false,
			.is_valid = true,
		};

		if (auto param_type = param->get_param_type(offset); param_type == ::PARAM_TYPE::STRING) {
			auto const mode_str = std::string_view{ param->get_param_string(offset) };
			if (mode_str == "managed"sv) ret.mode = cache_mode::Managed;
			else if (mode_str == "shared"sv) ret.mode = cache_mode::Shared;
			else if (ret.is_valid) {
				ret.is_valid = false;
				param->set_error(std::format(
					"bad argument #{}, string 'managed' or 'shared' expected.",
					offset + 1).c_str());
			}
		}
		else if (ret.is_valid && param_type != PARAM_TYPE::NONE && param_type != PARAM_TYPE::NIL) {
			ret.is_valid = false; param->set_error(error_mes(offset, "string"sv).c_str());
		}
		if (ret.is_valid && ret.mode == cache_mode::Shared) {
			auto const p = render_param::from_args(param, offset + 1);
			ret.scene_id = p.scene_id;
			ret.render_id = p.render_id;
			ret.is_ref = p.is_ref;
			ret.is_valid = p.is_valid;
		}
		return ret;
	}
};
void copy_param_to_array(::OBJECT_IMAGE_PARAM const& params, double(&arr)[13])
{
	arr[ 0] = params.x;
	arr[ 1] = params.y;
	arr[ 2] = params.z;

	arr[ 3] = params.rx;
	arr[ 4] = params.ry;
	arr[ 5] = params.rz;

	arr[ 6] = params.sx;
	arr[ 7] = params.sy;
	arr[ 8] = params.sz;

	arr[ 9] = params.cx;
	arr[10] = params.cy;
	arr[11] = params.cz;

	arr[12] = params.alpha;
}

////////////////////////////////
// interface functions.
////////////////////////////////
void get_cache_list(::SCRIPT_MODULE_PARAM* param)
{
	// mode: string? # キャッシュのモード．"managed" または "shared". 省略時は "managed".
	// scene_id: integer? # mode が "shared" の場合，`obj.scene_id` を渡すこと．
	// render_id: integer? # mode が "shared" の場合，`obj.getinfo("rendering_id")` を渡すこと．
	// is_ref: boolean? # mode が "shared" の場合，`obj.getinfo("reference_frame")` を渡すこと．
	// return: { ["name1"]: size_code1, ... } # キャッシュのリスト．名前は一時キャッシュなら "cache:****" の形，長期キャッシュならその名前．size_code は 0xWWWWHHHH の形で幅と高さを記述．
	// remarks: 引数が不正な場合，Lua エラーを発生させる．
	// ils.get_cache_list(mode, scene_id, render_id, is_ref)
	auto const p = cache_param::from_args(param, 0);
	if (!p.is_valid) return;

	std::vector<std::pair<std::string, int32_t>> items{};
	switch (p.mode) {
	case cache_param::cache_mode::Managed:
	{
		items = { std::from_range, Cache::Image::managed_cache.list
			| std::views::filter([](auto const& p) { return !p.second.is_deleted(); })
			| std::views::transform([](auto const& p) { return std::make_pair(
				String_Service::to_string(p.first),
				(p.second.width << 16) | p.second.height
			); })
		};
		break;
	}
	case cache_param::cache_mode::Shared:
	{
		auto const it = Cache::Image::scene_cache.find(p.scene_id);
		if (it != Cache::Image::scene_cache.end() &&
			p.render_id == (p.is_ref ? it->second.ref_render_id : it->second.main_render_id)) {
			items = { std::from_range, (p.is_ref ? it->second.ref : it->second.main)
				| std::views::transform([](auto const& p) { return std::make_pair(
					String_Service::to_string(p.first),
					(p.second.width << 16) | p.second.height
				); })
			};
		}
		break;
	}
	[[unlikely]] default: return;
	}
	std::vector<char const*> names = { std::from_range, items
		| std::views::transform([](auto const& p) { return p.first.c_str(); })
	};
	std::vector<int32_t> sizes = { std::from_range, items
		| std::views::transform([](auto const& p) { return p.second; })
	};
	param->push_result_table_int(names.data(), sizes.data(), static_cast<int>(names.size()));
}
void get_cache_data(::SCRIPT_MODULE_PARAM* param)
{
	// name: string # キャッシュの名前．一時キャッシュなら "cache:****" の形，長期キャッシュならその名前．
	// mode: string? # キャッシュのモード．"managed" または "shared". 省略時は "managed".
	// scene_id: integer? # mode が "shared" の場合，`obj.scene_id` を渡すこと．
	// render_id: integer? # mode が "shared" の場合，`obj.getinfo("rendering_id")` を渡すこと．
	// is_ref: boolean? # mode が "shared" の場合，`obj.getinfo("reference_frame")` を渡すこと．
	// return: param: { x, y, z; rx, ry, rz; sx, sy, sz; cx, cy, cz; alpha } # ::OBJECT_IMAGE_PARAM の情報．
	// return: w: integer # 幅．
	// return: h: integer # 高さ．
	// remarks: 引数が不正な場合，Lua エラーを発生させる．対象キャッシュが存在しないなどで取得できない場合，戻り値なしで警告メッセージをログに記録．
	// ils.get_cache_params(name, mode, scene_id, render_id, is_ref)
	if (param->get_param_type(0) != ::PARAM_TYPE::STRING) {
		param->set_error(error_mes(1, "string"sv).c_str());
		return;
	}
	auto const name = String_Service::to_wstring(param->get_param_string(0));
	auto const p = cache_param::from_args(param, 1);
	if (!p.is_valid) return;

	int w = 0, h = 0;
	double ret[13]{
		0, 0, 0,
		0, 0, 0,
		1, 1, 1,
		0, 0, 0,
		1,
	};

	switch (p.mode) {
	case cache_param::cache_mode::Managed:
	{
		auto const it = Cache::Image::managed_cache.list.find(name);
		if (it != Cache::Image::managed_cache.list.end()) {
			auto& data = it->second;
			if (!data.is_deleted()) {
				w = data.width; h = data.height;
				copy_param_to_array(data.params, ret);
				data.last_used = Cache::Image::managed_cache_item::clock::now();
			}
			else {
				AviUtl2::logging::warn(
					std::format(L"managed cache {:?} was deleted.", name).c_str());
				return;
			}
		}
		else {
			AviUtl2::logging::warn(
				std::format(L"cannot find managed cache {:?}.", name).c_str());
			return;
		}
		break;
	}
	case cache_param::cache_mode::Shared:
	{
		if (name.starts_with(L"cache:"sv)) {
			auto const it1 = Cache::Image::scene_cache.find(p.scene_id);
			if (it1 != Cache::Image::scene_cache.end() &&
				p.render_id == (p.is_ref ? it1->second.ref_render_id : it1->second.main_render_id)) {
				auto const& list = p.is_ref ? it1->second.ref : it1->second.main;
				auto const it = list.find(name);
				if (it != list.end()) {
					auto const& data = it->second;
					w = data.width; h = data.height;
					copy_param_to_array(data.params, ret);
				}
			}

			if (w <= 0 || h <= 0) {
				AviUtl2::logging::warn(
					std::format(L"cannot find data for cache {:?}.", name).c_str());
				return;
			}
		}
		else {
			AviUtl2::logging::warn(
				std::format(L"cahce name must be of the form 'cache:****', got {:?}.", name).c_str());
			return;
		}
		break;
	}
	[[unlikely]] default: return;
	}

	constexpr char const* field_names[] = {
		"x", "y", "z",
		"rx", "ry", "rz",
		"sx", "sy", "sz",
		"cx", "cy", "cz",
		"alpha",
	};
	param->push_result_table_double(const_cast<char const**>(field_names),
		ret, static_cast<int>(std::size(ret)));
	param->push_result_int(w);
	param->push_result_int(h);
}

void get_inline_scene_depth(::SCRIPT_MODULE_PARAM* param)
{
	// scene_id: integer? # `obj.scene_id` を渡すこと．
	// render_id: integer? # `obj.getinfo("rendering_id")` を渡すこと．
	// is_ref: boolean? # `obj.getinfo("reference_frame")` を渡すこと．
	// return: integer # inline scene の階層の深さ．0 以上の整数で，0 だと inline scene なし．
	// remarks: 引数が不正な場合，Lua エラーを発生させる．
	// ils.get_inline_scene_depth(scene_id, render_id, is_ref)
	auto const p = render_param::from_args(param, 0);
	if (!p.is_valid) return;

	if (auto const it = Cache::Image::scene_stacks.find(p.scene_id);
		it != Cache::Image::scene_stacks.end()) {
		if (auto const& scene = it->second;
			p.render_id == (p.is_ref ? scene.ref_render_id : scene.main_render_id)) {

			// stack is valid. return its size.
			param->push_result_int(static_cast<int>(
				p.is_ref ? scene.ref_count : scene.main.size()));
			return;
		}
	}

	// not initialized, thus no inline scenes.
	param->push_result_int(0);
	return;
}

void version(::SCRIPT_MODULE_PARAM* param)
{
	param->push_result_string(PLUGIN_VERSION);
}

constinit ::SCRIPT_MODULE_FUNCTION functions[] = {
#define ITEM(name) { L"" #name, &name }

	ITEM(get_cache_list),
	ITEM(get_cache_data),
	ITEM(get_inline_scene_depth),
	ITEM(version),

#undef ITEM
	{ nullptr, nullptr },
};
ANON_NS_E

////////////////////////////////
// exports.
////////////////////////////////
#define MODULE_NAME	L"InlineScene_S"
constinit wchar_t const* const InlineScene_S::Module::name = MODULE_NAME;
constinit ::SCRIPT_MODULE_TABLE InlineScene_S::Module::table{
	.information = PLUGIN_INFO_FMT(MODULE_NAME, PLUGIN_VERSION, PLUGIN_AUTHOR),
	.functions = functions,
};
