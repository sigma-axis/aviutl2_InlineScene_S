/*
The MIT License (MIT)

Copyright (c) 2026 sigma-axis

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the “Software”), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED “AS IS”, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
*/

#include <cstdint>
#include <cstddef>
#include <string>
using namespace std::string_literals;
using namespace std::string_view_literals;

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <filter2.h>

#include "logging.hpp"
#include "InlineScene_S.hpp"
#include "InlineScene_Cache.hpp"
#include "Filters_Common.hpp"
#include "Filter_Load.hpp"
using namespace InlineScene_S;
namespace Common = InlineScene_S::Filters::Common;

#define ANON_NS_B namespace {
#define ANON_NS_E }


ANON_NS_B
////////////////////////////////
// core functionalities.
////////////////////////////////
bool filter_image_core(::FILTER_PROC_VIDEO* video,
	std::wstring const& name, Cache::Image::cache_type cache_type,
	std::wstring const& dest, bool restore_params, bool composite_rot)
{
	switch (cache_type) {
	default:
	case Common::cache_type::Shared:
	{
		auto& list = Cache::Image::scene_cache[video->scene->id];
		list.scene_id = video->scene->id;
		return list.load(video, name, dest, restore_params, composite_rot);
	}
	case Common::cache_type::Managed:
	{
		return Cache::Image::managed_cache.load(video, name, dest,
			restore_params, composite_rot);
	}
	}
}
bool filter_sound_core(::FILTER_PROC_AUDIO* audio, std::wstring const& name, bool restore_params)
{
	auto& list = Cache::Sound::scene_cache[audio->scene->id];
	list.scene_id = audio->scene->id;
	return list.load(audio, name, restore_params);
}

////////////////////////////////
// setting parameters.
////////////////////////////////
namespace params_obj
{
	::FILTER_ITEM_SELECT cache_type{ Common::cache_type::option_name, static_cast<int>(Common::cache_type::default_value), Common::cache_type::list };
	::FILTER_ITEM_STRING cache_name{ L"保存名", L"scene1" };
	::FILTER_ITEM_CHECK_SECTION restore_params_image{ L"位置や回転も復元", true, false };
	::FILTER_ITEM_CHECK_SECTION composite_rot{ L"回転の合成", true, false };
	::FILTER_ITEM_CHECK_SECTION restore_params_sound{ L"音量設定も復元", true, false };

	namespace hide_rules
	{
		using enum ::FILTER_ITEM_HIDE_RULE::OPERATOR;
		::FILTER_ITEM_HIDE_RULE hide_composite_rot{ composite_rot.name, restore_params_image.name, EQUAL, 0 };

		::FILTER_ITEM_HIDE_RULE hide_out_cache_type{ cache_type.name, L"output", EQUAL, 2 };
		::FILTER_ITEM_HIDE_RULE hide_out_params_image{ restore_params_image.name, L"output", EQUAL, 2 };
		::FILTER_ITEM_HIDE_RULE hide_out_composite_rot{ composite_rot.name, L"output", EQUAL, 2 };
		::FILTER_ITEM_HIDE_RULE hide_out_params_sound{ restore_params_sound.name, L"output", EQUAL, 1 };
	}

	constexpr void* all[] = {
		&cache_type,
		&cache_name,
		&restore_params_image,
		&composite_rot,
		&restore_params_sound,

		&hide_rules::hide_composite_rot,
		&hide_rules::hide_out_cache_type,
		&hide_rules::hide_out_params_image,
		&hide_rules::hide_out_composite_rot,
		&hide_rules::hide_out_params_sound,
		nullptr,
	};
}

namespace params_anm
{
	constinit static ::FILTER_ITEM_SELECT::ITEM list[] = {
		{ L"shared", static_cast<int>(Common::cache_type::Shared) },
		{ L"managed", static_cast<int>(Common::cache_type::Managed) },
		{ nullptr, },
	};
	::FILTER_ITEM_SELECT cache_type{ L"mode", static_cast<int>(Common::cache_type::Managed), list };
	::FILTER_ITEM_STRING cache_name{ L"name", L"scene1" };
	::FILTER_ITEM_STRING destination{ L"dest", L"object" }; // "object", "tempbuffer", or "cache:****".

	constexpr void* all[] = {
		&cache_type,
		&cache_name,
		&destination,
		nullptr,
	};
}

////////////////////////////////
// entry points.
////////////////////////////////
bool filter_obj_image(::FILTER_PROC_VIDEO* video)
{
	using namespace params_obj;
	return filter_image_core(video, cache_name.value,
		static_cast<Cache::Image::cache_type>(cache_type.value),
		L"object"s, restore_params_image.value, composite_rot.value);
}
bool filter_obj_sound(::FILTER_PROC_AUDIO* audio)
{
	using namespace params_obj;
	return filter_sound_core(audio, cache_name.value, restore_params_sound.value);
}
bool filter_anm_image(::FILTER_PROC_VIDEO* video)
{
	using namespace params_anm;
	std::wstring const dest = destination.value;
	if (dest == L"object"sv || dest == L"tempbuffer"sv || dest.starts_with(L"cache:"sv)) {
		filter_image_core(video, cache_name.value,
			static_cast<Cache::Image::cache_type>(cache_type.value), dest, false, false);
		return true;
	}
	else {
		auto const mes = std::format(
			L"[{}] \"dest\" must be \"object\", \"tempbuffer\", or the form \"cache:****\". Got {:?}.",
			Filters::load_anm.name, dest);
		AviUtl2::logging::log(mes.c_str());
		return false;
	}
}

ANON_NS_E

////////////////////////////////
// exports.
////////////////////////////////
#define FILTER_NAME_OBJ	L"InlineScene_S読み出し"
constinit ::FILTER_PLUGIN_TABLE InlineScene_S::Filters::load_obj{
	.flag = ::FILTER_PLUGIN_TABLE::FLAG_VIDEO | ::FILTER_PLUGIN_TABLE::FLAG_AUDIO | ::FILTER_PLUGIN_TABLE::FLAG_INPUT,
	.name = FILTER_NAME_OBJ,
	.label = PLUGIN_NAME,
	.information = PLUGIN_INFO_FMT(FILTER_NAME_OBJ, PLUGIN_VERSION, PLUGIN_AUTHOR),
	.items = const_cast<void**>(params_obj::all),
	.func_proc_video = &filter_obj_image,
	.func_proc_audio = &filter_obj_sound,
};

#define FILTER_NAME_ANM	L"InlineScene_S.LoadCacheImage"
constinit ::FILTER_PLUGIN_TABLE InlineScene_S::Filters::load_anm{
	.flag = ::FILTER_PLUGIN_TABLE::FLAG_VIDEO | ::FILTER_PLUGIN_TABLE::FLAG_HIDEMENU,
	.name = FILTER_NAME_ANM,
	.label = PLUGIN_NAME,
	.information = PLUGIN_INFO_FMT(FILTER_NAME_ANM, PLUGIN_VERSION, PLUGIN_AUTHOR),
	.items = const_cast<void**>(params_anm::all),
	.func_proc_video = &filter_anm_image,
};
