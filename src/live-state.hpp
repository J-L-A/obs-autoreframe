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

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Tracks whether OBS is sending video anywhere (stream, recording, virtual
 * camera or replay buffer). While it is, the filter never renders its
 * analysis views, so they can only ever appear in local previews.
 */
void live_state_init(void);
void live_state_shutdown(void);

#ifdef __cplusplus
}

bool live_output_active();
#endif
