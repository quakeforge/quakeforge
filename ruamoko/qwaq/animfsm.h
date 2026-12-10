#ifndef __animfsm_h
#define __animfsm_h

#include <scene.h>
#include "fsm.h"
#include "pga3d.h"

typedef @handle plitem_h plitem_t;

@interface AnimState : FSMState
{
@public
	string clipname;
	plitem_t clips;
	plitem_t event_clips;
	int start_event;
	float start_time;
	animstate_t anim;
	animstate_t rmanim;
	int num_clips;
	int num_event_clips;

	bool ignore_root_motion;
	bool is_blend_transition;
	int blend_source_slot;
	int blend_target_slot;
	FSMAction *blend_metrics;
}
-freeze:(bool)frozen slot:(int)slot;
-reset;
-update:(float)dt;
-setWeight:(float)weight slot:(int)slot;
-(motor_t)rootMotion;
@end

@interface AnimFSM : FSM
{
	Array *anim_events;
	transform_t trans;
	entity_t ent;

	bool root_enabled;
	motor_t root_anchor;	// entity motor at start of animation
	motor_t root_motion;	// relative motor from root motion track
	float dt;
	bool clip_ended;

	// used when currentState.is_blend_transition is true
	float anim_blend;
	float anim_blend_rate;
}
-setEntity:(entity_t) ent;
-pivotRoot:(motor_t) m;
-enableRootMotion:(bool)enabled;
-updateAnchor;
-(float)anim_blend;
@end

#endif//__animfsm_h
