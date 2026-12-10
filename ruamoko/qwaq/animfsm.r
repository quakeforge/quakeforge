#include <string.h>
#include <runtime.h>
#include <Array.h>

#include "animfsm.h"
#include "armature.h"

void printf(string fmt, ...);

@implementation AnimState

-(void)awakeFromArchive
{
	int ind = strchr (clipname, ':');
	string mod_name = str_mid (clipname, 0, ind);
	auto arma = qfa_find_armature (mod_name);
	auto rmarma = qfa_find_armature ("rm|" + mod_name);

	cliphandle_t *clips = nil;
	cliphandle_t *rmclips = nil;
	cliphandle_t *evclips = nil;

	//printf ("AnimState: %s\n", name);
	if (self.clips) {
		int count = PL_A_NumObjects (self.clips);
		clips = obj_malloc (count * sizeof (cliphandle_t));
		rmclips = obj_malloc (sizeof (cliphandle_t));
		for (int i = 0; i < count; i++) {
			string name = PL_String (PL_ObjectAtIndex (self.clips, i));
			clips[i] = qfa_find_clip (name);
			rmclips[i] = qfa_find_clip ("rm|" + name);
			//printf ("%s %d %d\n", name, clips[i], rmclips[i]);
		}
		num_clips = count;
	} else {
		clips = obj_malloc (sizeof (cliphandle_t));
		rmclips = obj_malloc (sizeof (cliphandle_t));
		string name = clipname;
		clips[0] = qfa_find_clip (name);
		rmclips[0] = qfa_find_clip ("rm|" + name);
		//printf ("%s %d %d\n", name, clips[0], rmclips[0]);
		num_clips = 1;
	}

	if (event_clips) {
		int count = PL_A_NumObjects (event_clips);
		evclips = obj_malloc (count * sizeof (cliphandle_t));
		for (int i = 0; i < count; i++) {
			string evname = PL_String (PL_ObjectAtIndex (event_clips, i));
			evname = "ev|" + evname;
			evclips[i] = qfa_find_clip (evname);
			//printf ("%s %d\n", evname, evclips[i]);
		}
		num_event_clips = count;
	} else {
		evclips = obj_malloc (sizeof (cliphandle_t));
		string evname = "ev|" + clipname;
		evclips[0] = qfa_find_clip (evname);
		//printf ("%s %d\n", evname, evclips[0]);
		num_event_clips = 1;
	}

	anim = qfa_create_animation (clips, num_clips, evclips, num_event_clips,
								 false, arma);
	rmanim = qfa_create_animation (rmclips, num_clips, nil, 0, false, rmarma);
	//printf ("%d %d\n", anim, rmanim);

	for (int i = 0; i < num_clips; i++) {
		qfa_set_clip_loop (anim, i, false);
		qfa_set_clip_loop (rmanim, i, false);
	}
	for (int i = 0; i < num_event_clips; i++) {
		qfa_set_clip_loop (anim, num_clips + i, false);
	}

	if (start_event) {
		auto event = qfa_find_event (anim, start_event);
		if (event) {
			start_time = event.start_frac * qfa_clip_duration (clips[0]);
		}
	}

	obj_free (clips);
	obj_free (rmclips);
	obj_free (evclips);

	[super awakeFromArchive];
}

-freeze:(bool)frozen slot:(int)slot
{
	//FIXME should look into freezing event clips, but the problem is knowing
	//which one. Freeze them all?
	qfa_set_clip_frozen (anim,   slot, frozen);
	qfa_set_clip_frozen (rmanim, slot, frozen);
	return self;
}

-reset
{
	qfa_reset_anim (anim);
	qfa_reset_anim (rmanim);
	return self;
}

-setWeight:(float)weight slot:(int)slot
{
	qfa_set_clip_weight (anim,   slot, weight);
	qfa_set_clip_weight (rmanim, slot, weight);
	return self;
}

-update:(float)dt
{
	qfa_update_anim (anim, dt);
	qfa_update_anim (rmanim, dt);
	return self;
}

-(motor_t)rootMotion
{
	if (ignore_root_motion) {
		static motor_t i = { .scalar = 1 };
		return i;
	}
	arm_motor_t M;
	qfa_get_pose_motors (rmanim, &M);
	return M.m;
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

-(void)sendEvents:(animstate_t)anim
{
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
}

-updateAnchor
{
	auto state = (AnimState *)currentState;
	Entity_SetAnimstate (ent, state.anim);
	root_anchor = make_motor (Transform_GetWorldPosition (trans),
							  Transform_GetWorldRotation (trans));
	auto m = [state rootMotion];
	root_anchor = root_anchor * ~m;
	return self;
}

-(void)update:(float)dt
{
	auto state = (AnimState *)currentState;
	animstate_t anim = state.anim;
	if (state.is_blend_transition) {
		anim_blend += dt * anim_blend_rate;
		if (anim_blend >= 1) {
			clip_ended = true;
		}

		[state setWeight:(1 - anim_blend) slot:state.blend_source_slot];
		[state setWeight:anim_blend       slot:state.blend_target_slot];
	}
	[state update:dt];
	auto root_motion = [state rootMotion];
	if (root_enabled) {
		set_transform (root_anchor * root_motion, trans);
	}
	//FIXME because the event tracks aren't frozen, they continue to progress
	//and cause premature end of animation.
	if (!state.is_blend_transition) {
		[self sendEvents:anim];
	}

	[super update:dt];
}

- (void)transitionTo:(FSMState *)nextState viaEvent:(FSMEvent *)event
{
	[super transitionTo:nextState viaEvent:event];

	auto state = (AnimState *) currentState;
	auto anim = state.anim;

	[state reset];

	if (state.is_blend_transition) {

		vec3 blend_metrics = '0 0 1';
		if (state.blend_metrics) {
			//printf ("blend_metrics: %@\n", state.blend_metrics);
			blend_metrics = [state.blend_metrics evaluateVec3];
			//printf ("   %v2f\n", blend_metrics);
		}
		float src_dur = qfa_get_clip_duration (anim, state.blend_source_slot);
		float tgt_dur = qfa_get_clip_duration (anim, state.blend_target_slot);
		//FIXME allow direct setting of clip time (using fraction) that works
		//even for frozen tracks.
		[state freeze:true slot:state.blend_source_slot];
		[state update:blend_metrics.y * tgt_dur];
		[state freeze:true slot:state.blend_target_slot];

		[state freeze:false slot:state.blend_source_slot];
		[state update:blend_metrics.x * src_dur];
		[state freeze:true slot:state.blend_source_slot];

		anim_blend = 0.0f;
		anim_blend_rate = blend_metrics.z;
		[state setWeight:1 slot:state.blend_source_slot];
		[state setWeight:0 slot:state.blend_target_slot];

		// Zero-delta pass to bake the palette
		[state update:0];
	} else if (state.start_time) {
		// advance only if start_time is non-zero to avoid losing any instant
		// events at the beginning of the animation
		[state update:state.start_time];
	} else {
		[self sendEvents:state.anim];
	}
	[self updateAnchor];
	clip_ended = false;
}

-(float)anim_blend
{
	return anim_blend;
}

@end
