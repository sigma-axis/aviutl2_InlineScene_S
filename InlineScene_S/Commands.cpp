/*
The MIT License (MIT)

Copyright (c) 2026 sigma-axis

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the “Software”), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED “AS IS”, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
*/

#include <cstdint>
#include <cstddef>
#include <cmath>
#include <vector>
#include <map>
#include <string>
using namespace std::string_literals;
using namespace std::string_view_literals;

#include <format>
#include <ranges>
#include <algorithm>

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <plugin2.h>

#include "logging.hpp"

#include "InlineScene_S.hpp"
#include "Commands.hpp"
using namespace InlineScene_S;

#define ANON_NS_B namespace {
#define ANON_NS_E }


ANON_NS_B;
////////////////////////////////
// helper functions.
////////////////////////////////
namespace aliases
{
	namespace begin
	{
		constexpr auto both = u8R"(
[Object]
[Object.0]
effect.name=InlineScene_Sここから
[Object.1]
effect.name=映像再生
)"sv;
		constexpr auto image = u8R"(
[Object]
[Object.0]
effect.name=InlineScene_Sここから
[Object.1]
effect.name=標準描画
)"sv;
		constexpr auto sound = u8R"(
[Object]
[Object.0]
effect.name=InlineScene_Sここから
[Object.1]
effect.name=音声再生
)"sv;
	}
	namespace end
	{
		constexpr auto both = u8R"(
[Object]
[Object.0]
effect.name=InlineScene_Sここまで
[Object.1]
effect.name=映像再生
)"sv;
		constexpr auto image = u8R"(
[Object]
[Object.0]
effect.name=InlineScene_Sここまで
[Object.1]
effect.name=標準描画
)"sv;
		constexpr auto sound = u8R"(
[Object]
[Object.0]
effect.name=InlineScene_Sここまで
[Object.1]
effect.name=音声再生
)"sv;
	}
}
bool check_space(EDIT_SECTION* edit, int layer, int frame_begin, int frame_end, auto&& pred_exception)
{
	int f = frame_begin;
	while (f <= frame_end) {
		auto const obj = edit->find_object(layer, f);
		if (obj == nullptr) break;
		auto const rng = edit->get_object_layer_frame(obj);
		if (!pred_exception(obj) && rng.start <= frame_end) return false;
		f = rng.end + 1;
	}
	return true;
}
void embrace_selected_objects_core(EDIT_SECTION* edit)
{
	int const num_sel_obj = edit->get_selected_object_num();
	if (num_sel_obj <= 0) {
		AviUtl2::logging::warn(L"No objects selected!");
		return;
	}

	// determine the range of the selected objects ("holes" are filled).
	struct range {
		int start, end;
		constexpr int length() const { return end - start + 1; }
	};
	std::map<int, range> sel_range{};
	for (int i = 0; i < num_sel_obj; i++) {
		auto const obj = edit->get_selected_object(i);
		auto const rng = edit->get_object_layer_frame(obj);
		if (auto const [it, is_new] = sel_range.try_emplace(rng.layer, rng.start, rng.end);
			!is_new) {
			auto& r = it->second;
			r.start = std::min(r.start, rng.start);
			r.end = std::max(r.end, rng.end);
		}
	}

	// determine the target objects being embraced.
	std::map<OBJECT_HANDLE, OBJECT_LAYER_FRAME> objects{};
	range frame_range{ edit->info->frame_max + 1, -1 },
		layer_range{ edit->info->layer_max + 1, -1 };
	for (auto const& [layer, r] : sel_range) {
		int f = r.start;
		while (f <= r.end) {
			auto const obj = edit->find_object(layer, f);
			auto const rng = edit->get_object_layer_frame(obj);
			objects.emplace(obj, rng);
			f = rng.end + 1;
		}

		frame_range.start = std::min(frame_range.start, r.start);
		frame_range.end = std::max(frame_range.end, r.end);
		layer_range.start = std::min(layer_range.start, layer);
		layer_range.end = std::max(layer_range.end, layer);
	}

	// find the space to place objects.
	int begin_layer = -1, end_layer = -1, move_layer = 0;

	// first, check the layers above and below.
	if (layer_range.start > 0) {
		bool ok = true;
		auto obj = edit->find_object(layer_range.start - 1, frame_range.start);
		if (obj != nullptr) {
			auto const rng = edit->get_object_layer_frame(obj);
			if (rng.start <= frame_range.end) ok = false;
		}
		obj = edit->find_object(layer_range.end + 1, frame_range.start);
		if (obj != nullptr) {
			auto const rng = edit->get_object_layer_frame(obj);
			if (rng.start <= frame_range.end) ok = false;
		}
		if (ok) {
			begin_layer = layer_range.start - 1;
			end_layer = layer_range.end + 1;
		}
	}

	// second, check the space to move objects one layer down.
	if (begin_layer == end_layer) {
		bool ok = true;
		for (auto const& [layer, r] : sel_range) {
			if (!ok) break;
			ok = check_space(edit, layer + 1, r.start, r.end,
				[&](auto obj) { return objects.contains(obj); });
		}

		if (ok) {
			// confirmed that objects can move. next, check the space to place new objects.
			ok = check_space(edit, layer_range.start, frame_range.start, frame_range.end,
				[&](auto obj) { return objects.contains(obj); });
			auto obj = edit->find_object(layer_range.end + 2, frame_range.start);
			if (obj != nullptr) {
				auto const rng = edit->get_object_layer_frame(obj);
				if (rng.start <= frame_range.end) ok = false;
			}
		}

		if (ok) {
			begin_layer = layer_range.start;
			end_layer = layer_range.end + 2;
			move_layer = +1;
		}
	}

	// third, check the space to move objects one layer up.
	if (begin_layer == end_layer && layer_range.start > 1) {
		bool ok = true;
		for (auto const& [layer, r] : sel_range) {
			if (!ok) break;
			ok = check_space(edit, layer - 1, r.start, r.end,
				[&](auto obj) { return objects.contains(obj); });
		}

		if (ok) {
			// confirmed that objects can move. next, check the space to place new objects.
			ok = check_space(edit, layer_range.end, frame_range.start, frame_range.end,
				[&](auto obj) { return objects.contains(obj); });
			auto obj = edit->find_object(layer_range.start - 2, frame_range.start);
			if (obj != nullptr) {
				auto const rng = edit->get_object_layer_frame(obj);
				if (rng.start <= frame_range.end) ok = false;
			}
		}

		if (ok) {
			begin_layer = layer_range.start - 2;
			end_layer = layer_range.end;
			move_layer = -1;
		}
	}

	if (begin_layer == end_layer) {
		AviUtl2::logging::warn(L"No space to place new objects!");
		return;
	}

	// move objects up or down, if necessary.
	if (move_layer != 0) {
		std::vector<OBJECT_HANDLE> seq{};
		for (auto const& [obj, _] : objects) seq.push_back(obj);
		std::sort(seq.begin(), seq.end(), [&](OBJECT_HANDLE l, OBJECT_HANDLE r) {
			auto const& r1 = objects[l];
			auto const& r2 = objects[r];
			if (r1.layer < r2.layer) return true;
			if (r1.layer > r2.layer) return false;
			return r1.start < r2.start;
		});
		if (move_layer > 0) std::reverse(seq.begin(), seq.end());

		for (auto const obj : seq) {
			auto const& r = objects[obj];
			edit->move_object(obj, r.layer + move_layer, r.start);
		}
	}

	// determine the selected objects are image-only, sound-only or both mixed.
	bool has_image = false, has_sound = false;
	for (auto const& [obj, _] : objects) {
		int const n = edit->get_effect_list(obj, nullptr, 0);
		if (n <= 0) continue;
		std::vector<EFFECT_HANDLE> effs{};
		effs.resize(n);
		if (n != edit->get_effect_list(obj, effs.data(), n)) continue;
		for (auto const e : effs) {
			int type, flag;
			if (!edit->get_effect_type_flag(e, &type, &flag)) continue;
			if (type != EDIT_HANDLE::EFFECT_TYPE_OUTPUT) continue; // ignore filters other than output.
			if ((flag & EDIT_HANDLE::EFFECT_FLAG_VIDEO) != 0) has_image = true;
			if ((flag & EDIT_HANDLE::EFFECT_FLAG_AUDIO) != 0) has_sound = true;
		}
		if (has_image && has_sound) break; // no need to look any more.
	}
	if (!has_image && !has_sound) has_image = has_sound = true; // fallback.

	// insert the two new objects.
	auto const& alias_begin =
		(has_image && has_sound) ? aliases::begin::both :
		has_image ? aliases::begin::image : aliases::begin::sound;
	auto const& alias_end =
		(has_image && has_sound) ? aliases::end::both :
		has_image ? aliases::end::image : aliases::end::sound;
	edit->create_object_from_alias(reinterpret_cast<char const*>(alias_begin.data()),
		begin_layer, frame_range.start, frame_range.length());
	edit->create_object_from_alias(reinterpret_cast<char const*>(alias_end.data()),
		end_layer, frame_range.start, frame_range.length());
}

ANON_NS_E

////////////////////////////////
// Exported functions.
////////////////////////////////

void Commands::surround_selected_objects(void*)
{
	AviUtl2::edit_handle->call_edit_section(embrace_selected_objects_core);
}
