#include <string.h>
#include <runtime.h>
#include <Array.h>

#include "animfsm.h"
#include "armature.h"

void printf(string fmt, ...);

@implementation AnimState

-(void)awakeFromArchive
{
	auto clip = qfa_find_clip (clipname);
	auto rmclip = qfa_find_clip ("rm|" + clipname);
	int ind = strchr (clipname, ':');
	string mod_name = str_mid (clipname, 0, ind);
	auto arma = qfa_find_armature (mod_name);
	auto rmarma = qfa_find_armature ("rm|" + mod_name);
	int num_event_clips;

	if (event_clips) {
		int count = PL_A_NumObjects (event_clips);
		cliphandle_t *evclips = obj_malloc (count * sizeof (cliphandle_t));
		for (int i = 0; i < count; i++) {
			string evname = PL_String (PL_ObjectAtIndex (event_clips, i));
			evname = "ev|" + evname;
			evclips[i] = qfa_find_clip (evname);
		}
		anim = qfa_create_animation (&clip, 1, evclips, count, false, arma);
		obj_free (evclips);
		num_event_clips = count;
	} else {
		auto evclip = qfa_find_clip ("ev|" + clipname);
		anim = qfa_create_animation (&clip, 1, &evclip, 1, false, arma);
		num_event_clips = 1;
	}
	qfa_set_clip_loop (anim, 0, false);

	for (int i = 0; i < num_event_clips; i++) {
		qfa_set_clip_loop (anim, 1 + i, false);
	}
	rmanim = qfa_create_animation (&rmclip, 1, nil, 0, false, rmarma);
	qfa_set_clip_loop (rmanim, 0, false);
}

@end

@implementation AnimFSM
-setEntity:(entity_t) ent
{
	self.ent = ent;
	trans = Entity_GetTransform (ent);
	return self;
}

-pivotRoot:(motor_t) m
{
	root_anchor = m * root_anchor;
	return self;
}

-enableRootMotion:(bool)enabled
{
	root_enabled = enabled;
	return self;
}

-(bool)check
{
	return clip_ended;
}

-(void)update:(float)dt
{
	//printf ("fsm update %s %g\n", [current_state name], dt);
	animstate_t anim = current_anim;
	animstate_t rmanim = current_rmanim;
	qfa_update_anim (anim, dt);

	qfa_update_anim (rmanim, dt);
	arm_motor_t M;
	qfa_get_pose_motors (rmanim, &M);
	root_motion = M.m;
	if (root_enabled) {
		set_transform (root_anchor * root_motion, trans);
	}

	int num_events;
	auto events = qfa_get_events (anim, &num_events);
	if (num_events) {
		for (int i = 0; i < num_events; i++) {
			int id = events[i].data;
			float start = events[i].start_frac;
			float end = events[i].end_frac;
			[[anim_events objectAtIndex:id] invoke:self, id, start, end];
			if (id == 1) {//FIXME shouldn't hardcode
				clip_ended = true;
			}
		}
	}

	[super update:dt];
}

-(void)enter
{
	auto state = (AnimState *)currentState;
	//printf ("fsm enter %7s\n", state.name);
	current_anim = state.anim;
	current_rmanim = state.rmanim;
	qfa_reset_anim (current_anim);
	qfa_reset_anim (current_rmanim);
	Entity_SetAnimstate (ent, current_anim);
	root_anchor = make_motor (Transform_GetWorldPosition (trans),
					Transform_GetWorldRotation (trans));
	clip_ended = false;
}

@end
