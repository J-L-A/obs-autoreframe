/*
obs-autoreframe
Copyright (C) 2026 obs-autoreframe contributors

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

#include "live-state.hpp"

#include <obs-frontend-api.h>

#include <atomic>

namespace {

std::atomic<bool> g_streaming{false};
std::atomic<bool> g_recording{false};
std::atomic<bool> g_virtualcam{false};
std::atomic<bool> g_replay{false};

void refresh_all()
{
	g_streaming = obs_frontend_streaming_active();
	g_recording = obs_frontend_recording_active();
	g_virtualcam = obs_frontend_virtualcam_active();
	g_replay = obs_frontend_replay_buffer_active();
}

void on_frontend_event(enum obs_frontend_event event, void *)
{
	switch (event) {
	/* "Starting" already counts as live: the first frames are on their way. */
	case OBS_FRONTEND_EVENT_STREAMING_STARTING:
	case OBS_FRONTEND_EVENT_STREAMING_STARTED:
		g_streaming = true;
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
		g_streaming = false;
		break;
	case OBS_FRONTEND_EVENT_RECORDING_STARTING:
	case OBS_FRONTEND_EVENT_RECORDING_STARTED:
		g_recording = true;
		break;
	case OBS_FRONTEND_EVENT_RECORDING_STOPPED:
		g_recording = false;
		break;
	case OBS_FRONTEND_EVENT_VIRTUALCAM_STARTED:
		g_virtualcam = true;
		break;
	case OBS_FRONTEND_EVENT_VIRTUALCAM_STOPPED:
		g_virtualcam = false;
		break;
	case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTING:
	case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED:
		g_replay = true;
		break;
	case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED:
		g_replay = false;
		break;
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		refresh_all();
		break;
	default:
		break;
	}
}

} // namespace

extern "C" void live_state_init(void)
{
	obs_frontend_add_event_callback(on_frontend_event, nullptr);
}

extern "C" void live_state_shutdown(void)
{
	obs_frontend_remove_event_callback(on_frontend_event, nullptr);
}

bool live_output_active()
{
	return g_streaming || g_recording || g_virtualcam || g_replay;
}
