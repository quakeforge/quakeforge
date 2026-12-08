#include <math.h>
#include <input.h>
#include <sound.h>
#include <PropertyList.h>
#include "animfsm.h"
#include "gizmo.h"
#include "physics.h"
#include "player.h"
#include "playercam.h"
#include "qwaq-ed.h"

void printf(string fmt, ...);

static string player_plist =
#embed "config/player.plist"
;

in_axis_t *move_forward;
in_axis_t *move_side;
in_axis_t *move_up;
in_axis_t *move_pitch;
in_axis_t *move_yaw;
in_axis_t *move_roll;
in_axis_t *look_forward;
in_axis_t *look_right;
in_axis_t *look_up;
in_button_t *shift;
in_button_t *move_jump;
in_button_t *move_walk;
in_button_t *target_lock;

#define MAX_TARGETS 16
int num_targets;
entity_t targets[MAX_TARGETS];

void add_target (entity_t tgt)
{
	if (num_targets < MAX_TARGETS) {
		targets[num_targets++] = tgt;
	}
}

@overload vector log (quaternion q)
{
	float a = (q * ~q).w;
	if (!a) {
		return '0 0 0';
	}
	float s = sqrt (a);
	float b = atan2 (s, q.s) / s;
	return q.v * b;
}

static @overload quaternion exp (vector v)
{
	float l = v • v;
	if (l == 0) {
		return '0 0 0 1';
	}
	float a = sqrt (l);
	auto sc = sincos (a);
	sc[0] /= a;
	return [v * sc[0], sc[1]];
}

@implementation Player
+(void)create_bindings
{
	move_forward = IN_CreateAxis ("move.forward", "Player Move Fore/Aft");
	move_side = IN_CreateAxis ("move.side", "Player Move Left/Right");
	move_up = IN_CreateAxis ("move.up", "Player Move Up/Down");
	move_pitch = IN_CreateAxis ("move.pitch", "Player Pitch");
	move_yaw = IN_CreateAxis ("move.yaw", "Player Yaw");
	move_roll = IN_CreateAxis ("move.roll", "Player Roll");
	shift = IN_CreateButton ("shift", "Player shift");
	move_jump = IN_CreateButton ("move.jump", "Player Jump");
	move_walk = IN_CreateButton ("move.walk", "Player Walk");
	look_forward = IN_CreateAxis ("look.forward", "Player Look Forward");
	look_right = IN_CreateAxis ("look.right", "Player Look Right");
	look_up = IN_CreateAxis ("look.up", "Player Look Up");
	target_lock = IN_CreateButton ("target.lock", "Player Target Lock");
}

-(void) jump: (in_button_t *) button
{
	if (button.state & inb_edge_down) {
		if (onground) {
			velocity.z += sqrt(10.0f);
			onground = false;
		}
		button.state &= inb_down;
	}
}

-(void) target_lock: (in_button_t *) button
{
	if (button.state & inb_edge_down) {
		button.state &= inb_down;
		if (!marker) {
			auto fwd = view;
			auto pos = [self pos];
			auto fwd_dir = pos ∨ fwd;
			fwd_dir /= sqrt (fwd_dir • ~fwd_dir);
			float best_dot = 0;
			entity_t best_tgt = nil;
			for (int i = 0; i < num_targets; i++) {
				auto xf = Entity_GetTransform (targets[i]);
				auto tgt = (point_t) Transform_GetWorldPosition (xf);
				auto dir = pos ∨ tgt;
				dir /= dir • ~dir;
				float dot = dir • fwd_dir;
				if (dot < best_dot) {
					best_dot = dot;
					best_tgt = targets[i];
				}
			}
			if (best_tgt) {
				marker = Scene_CreateEntity (scene);
				auto tx = Entity_GetTransform (best_tgt);
				auto mx = Entity_GetTransform (marker);
				Transform_SetParent (mx, tx);
				Transform_SetLocalPosition (mx, {0, 0, 0.5, 1});
				Entity_SetModel (marker, hexhair);
			}
		} else {
			Scene_DestroyEntity (marker);
			marker = nil;
			view_dist = cam_dist;
		}
	}
}

-initInScene:(scene_t) scene
{
	if (!(self = [super init])) {
		return nil;
	}
	self.scene = scene;

	auto ctx = [PLArchive archive];
	[ctx add:self withId:"player"];
	auto player_item = [PLItem fromString:player_plist];
	q_ent = load_entity (player_item, scene, ctx);
	[ctx finalize];

	get_component (q_ent, qent_fsm, &fsm);
	get_component (q_ent, qent_entity, &s_ent);
	get_component (q_ent, qent_transform, &xform);
	//FIXME rotation
	Transform_SetLocalRotation(xform, { 0, 0, 0.707106769, 0.707106769});
	Transform_SetLocalPosition(xform, {-5, 0, 0, 1});
	[[fsm setEntity:s_ent] start];
	//[fsm graph];

	hexhair = Model_Load ("progs/hexhair.mdl");

	onground = true;
	velocity = '0 0 0';

	IMP imp = [self methodForSelector: @selector (jump:)];
	IN_ButtonAddListener (move_jump, imp, self);
	imp = [self methodForSelector: @selector (target_lock:)];
	IN_ButtonAddListener (target_lock, imp, self);

	pitch = '1 0';
	yaw   = '1 0';
	cam_dist = 3;
	view_dist = cam_dist;

	@algebra (PGA) {
		chest = 1.5 * e021;
	}

	return self;
}

-(void)dealloc
{
	IMP imp = [self methodForSelector: @selector (jump)];
	IN_ButtonRemoveListener (move_jump, imp, self);
	imp = [self methodForSelector: @selector (target_lock:)];
	IN_ButtonRemoveListener (target_lock, imp, self);
	Scene_DestroyEntity (s_ent);
	[super dealloc];
}

+player:(scene_t) scene
{
	return [[[self alloc] initInScene:scene] autorelease];
}

quaternion
fromtorot(vector a, vector b)
{
	float ma = sqrt (a • a);
	float mb = sqrt (b • b);
	vector mb_a = mb * a;
	vector ma_b = ma * b;
	float den = 2 * ma * mb;
	float mba_mab = sqrt ((mb_a + ma_b) • (mb_a + ma_b));
	float c = mba_mab / den;
	vector v = (a × b) / mba_mab;
	if (mba_mab < 0.001 && a • b < 0) {
		v = '0 0 1';
		c = 0;
	}
	return quaternion(v.x, v.y, v.z, c);
}

point_t
Player_move (Player *self, float frametime)
{
	vector dpos = self.wish_vel;

	float r = self.view_dist * self.pitch.x;
	float v = fabs (dpos.y) * frametime;
	if (v > r) { v = r; }
	float s = v / (2 * r);
	float c = sqrt (1 - s * s);

	if (self.marker) {
		dpos.x += fabs(dpos.y) * s;
	} else {
		dpos.x -= fabs(dpos.y) * s;
	}
	dpos.y *= c;

	vector pos = Transform_GetLocalPosition (self.xform).xyz;
	self.onground = pos.z <= 0 && self.velocity.z <= 0;
	vector a = '0 0 0';
	vec2 dp = {
		.x = dpos.x * self.yaw.x - dpos.y * self.yaw.y,
		.y = dpos.x * self.yaw.y + dpos.y * self.yaw.x,
	};
	if (self.onground) {
		pos.z = 0;
		self.velocity.z = 0;
		self.velocity.x = dp.x;
		self.velocity.y = dp.y;

		auto y = self.yaw;
		if (dpos.y < 0) {
			s = -s;
		}
		self.yaw = { y.x * c - y.y * s, y.x * s + y.y * c };
	} else {
		a = '0 0 -1' * 9.81f;
	}
	self.velocity += a * frametime;
	pos += (self.velocity - 0.5 * a * frametime) * frametime;
	auto p = point_t (pos, 1);
	[self.fsm enableRootMotion:self.onground];
	if (!self.onground) {
		Transform_SetLocalPosition (self.xform, (vec4)p);
	}

	if (dp • dp) {
		//FIXME rotation
		vector fwd = Transform_Right (self.xform).xyz;
		//vector fwd = Transform_Forward (xform).xyz;
		quaternion drot = fromtorot (fwd, vector (dp, 0));
		drot = exp (self.turn_frac * log (drot));
		quaternion rot = Transform_GetLocalRotation (self.xform);
		Transform_SetLocalRotation (self.xform, drot * rot);

		auto r = ~(rotor_t) drot;
		auto m = (r • p) * ~p;
		[self.fsm pivotRoot:m];
	}
	return p;
}

void
Player_freecam (Player *self, float frametime)
{
	vector drot = {};
	//drot.x -= IN_UpdateAxis (move_roll);
	drot.y -= IN_UpdateAxis (move_pitch);
	drot.z -= IN_UpdateAxis (move_yaw);
	drot *= 5 * frametime;

	vec2 dp = {-self.pitch.y, self.pitch.x };
	self.pitch += dp * drot.y;
	if (self.pitch.y >  0.996194698) { self.pitch.y =  0.996194698; }
	if (self.pitch.y < -0.996194698) { self.pitch.y = -0.996194698; }
	if (self.pitch.x < 0.0871557427) { self.pitch.x = 0.0871557427; }

	vec2 dy = {-self.yaw.y, self.yaw.x };
	self.yaw += dy * drot.z;

	vec3 dir = {
		-IN_UpdateAxis (look_forward),
		-IN_UpdateAxis (look_right),
		-IN_UpdateAxis (look_up),
	};
	if (dir.xy) {
		self.yaw = dir.xy;
		self.pitch = {1, 0};
	}
	if (dir.z) {
		self.pitch = {1, dir.z};
	}

	self.yaw /= sqrt (self.yaw • self.yaw);
	self.pitch /= sqrt (self.pitch • self.pitch);

	// +pitch causes the view to tilt *down* which is correct for +Y left in
	// a right-handed system)
	self.view = (point_t) vec4(self.yaw * self.pitch.x, -self.pitch.y, 0);
}

-collect_input
{
	vector dpos = {};
	dpos.x -= IN_UpdateAxis (move_forward);
	dpos.y -= IN_UpdateAxis (move_side);
	dpos.z -= IN_UpdateAxis (move_up);
	dpos.x -= (move_walk.state & inb_down) * 0.5f;
	float mag = sqrt(dpos • dpos);
	if (mag < 1) {
		mag = 1;
	}
	wish_vel = dpos / mag;
	return self;
}

//FIXME instant events at the beginning of an animation get lost
//for now, doubles as left-contact
-(void)clip_end:(id)sender id:(uint)id start:(float)start end:(float)end
{
	//printf ("%@ %@ %d %g %g\n", self, sender, id, start, end);
}

-(void)contact:(id)sender id:(uint)id start:(float)start end:(float)end
{
	//printf ("contact %s\n", id < 6 ? "left" : "right");
	if (id < 6) {
		saw_left_contact = true;
		S_LocalSound ("foot1.wav");
	} else {
		saw_right_contact = true;
		S_LocalSound ("foot2.wav");
	}
}

-(void)heel:(id)sender id:(uint)id start:(float)start end:(float)end
{
	//printf ("heel %s\n", id < 6 ? "left" : "right");
	if (id < 6) {
		left_contact = true;
	} else {
		right_contact = true;
	}
	turn_frac = float (end - start) * ((left_contact && right_contact) ? 1 : 0.2f);
}

-(void)flat:(id)sender id:(uint)id start:(float)start end:(float)end
{
	//printf ("flat %s\n", id < 6 ? "left" : "right");
	if (id < 6) {
		left_contact = true;
	} else {
		right_contact = true;
	}
	turn_frac = float(end - start) * ((left_contact && right_contact) ? 1 : 0.5f);
}

-(void)toes:(id)sender id:(uint)id start:(float)start end:(float)end
{
	//printf ("toes %s\n", id < 6 ? "left" : "right");
	if (id < 6) {
		left_contact = true;
	} else {
		right_contact = true;
	}
	turn_frac = float (end - start) * ((left_contact && right_contact) ? 1 : 0.2f);
}

-(void)flight:(id)sender id:(uint)id start:(float)start end:(float)end
{
	//printf ("flight %s\n", !(id & 1) ? "left" : "right");
	turn_frac = 0;
	left_contact = false;
	right_contact = false;
}

-(void)stance:(id)sender id:(uint)id start:(float)start end:(float)end
{
	//printf ("stance %s\n", !(id & 1) ? "left" : "right");
	turn_frac = 1;
	left_contact = true;
	right_contact = true;
	if (id == 12) {
		left_stance = true;
	} else {
		right_stance = true;
	}
	stance_frac = end;
	stance_id = id;
	//printf ("stance %s %g %d %d\n", !(id & 1) ? "left" : "right", stance_frac, stance_id, id);
}

-think:(float)frametime
{
	[self collect_input];

	if (marker) {
		auto mx = Entity_GetTransform (marker);
		auto mp = (point_t) Transform_GetWorldPosition (mx);
		auto dir = [self pos] ∨ mp;
		view_dist = sqrt (dir • ~dir);
		dir /= view_dist;
		yaw = ((vec3)dir.bvect).xy;
		pitch.x = sqrt (yaw • yaw);
		pitch.y = -((vec3)dir.bvect).z;
		yaw /= pitch.x;
		self.view = (point_t) vec4(yaw * pitch.x, -pitch.y, 0);
	} else {
		Player_freecam (self, frametime);
	}
	saw_left_contact = saw_right_contact = false;
	self.frametime = frametime;
	[fsm update:frametime];
	left_stance = right_stance = false;

	auto pos = Player_move (self, frametime);

	[camera setFocus:view];
	point_t nest = pos + chest - cam_dist * view;
	if (marker) {
		@algebra (PGA) {
			nest += yaw.y * e032 - yaw.x * e013;
		}
	}
	[camera setNest:nest];

	return self;
}

-(point_t)pos
{
	return (point_t)Transform_GetWorldPosition (xform) + chest;
}

-setCamera:(PlayerCam *)camera
{
	self.camera = camera;
	return self;
}

-(bool)checkIdle
{
	float wv2 = wish_vel • wish_vel;
	return wv2 < 0.015625;
}

-(bool)checkWalk
{
	float wv2 = wish_vel • wish_vel;
	return wv2 >= 0.015625 && wv2 < 0.5625;
}

-(bool)checkIdleLeft
{
	float wv2 = wish_vel • wish_vel;
	return saw_left_contact && wv2 < 0.015625;
}

-(bool)checkIdleRight
{
	float wv2 = wish_vel • wish_vel;
	return saw_right_contact && wv2 < 0.015625;
}

-(bool)checkRunLeft
{
	float wv2 = wish_vel • wish_vel;
	return saw_left_contact && wv2 >= 0.5625;
}

-(bool)checkRunRight
{
	float wv2 = wish_vel • wish_vel;
	return saw_right_contact && wv2 >= 0.5625;
}

-(bool)checkWalkLeft
{
	float wv2 = wish_vel • wish_vel;
	return (left_stance || saw_left_contact)
		&& wv2 >= 0.015625 && wv2 < 0.5625;
}

-(bool)checkWalkRight
{
	float wv2 = wish_vel • wish_vel;
	return (right_stance || saw_right_contact)
		&& wv2 >= 0.015625 && wv2 < 0.5625;
}

-(bool)checkBlend
{
	return anim_blend >= 1;
}

-(void)showStance
{
	//printf ("showStance: %s\n", fsm.currentState.name);
	auto p1 = Transform_GetWorldPosition (xform);
	float len = stance_id == 13 ? stance_frac : -stance_frac;
	auto d = Transform_Forward (xform);//rotated;
	auto p2 = p1 - len * d;
	auto c = stance_id == 13 ? '1 0 0 1'f : '0 0 1 1'f;
	Gizmo_AddCapsule (p1, p2, 0.05, c);
	Gizmo_AddSphere (p1 + 0.5 * d, 0.025, '1 1 1 1'f);
	Gizmo_AddSphere (p1 + 1.0 * d, 0.05,  '1 1 1 1'f);
	Gizmo_AddSphere (p1 - 0.5 * d, 0.025, '1 1 1 1'f);
	Gizmo_AddSphere (p1 - 1.0 * d, 0.05,  '1 1 1 1'f);
}

-(void)startIdleWalk
{
	//printf ("stance_frac:%g %d\n", stance_frac, stance_id);
	//FIXME find a way to make this data-driven
	auto state = (AnimState *) fsm.currentState;
	auto anim = state.anim;
	auto rmanim = state.rmanim;
	//printf ("%d %d\n", anim, rmanim);
	qfa_reset_anim (anim);
	qfa_reset_anim (rmanim);
	qfa_set_clip_frozen (anim, 1, true);
	qfa_set_clip_frozen (rmanim, 1, true);
	qfa_event_t *event = qfa_find_event (anim, stance_id);
	float interval = event.end_frac - event.start_frac;
	float start_frac = stance_frac * interval + event.start_frac;
	float start_time = start_frac * qfa_get_clip_duration (anim, 0);
	//printf ("stance_frac:%g interval:%g event s:%g e:%g %d\n", stance_frac,
	//		interval, event.start_frac, event.end_frac, stance_id);

	//printf ("start_frac: %g start_time: %g\n", start_frac, start_time);
	qfa_update_anim (anim, start_time);
	qfa_update_anim (rmanim, start_time);
	qfa_set_clip_frozen (anim, 0, true);
	qfa_set_clip_frozen (anim, 2, true);
	qfa_set_clip_frozen (rmanim, 0, true);
	anim_blend = 0;
	anim_blend_rate = 4;
	qfa_set_clip_weight (anim,   0, (1 - anim_blend));
	qfa_set_clip_weight (rmanim, 0, (1 - anim_blend));
	qfa_set_clip_weight (anim,   1, anim_blend);
	qfa_set_clip_weight (rmanim, 1, anim_blend);
	qfa_update_anim (anim, 0);
	qfa_update_anim (rmanim, 0);
	[fsm updateAnchor];
}

-(void)updateBlend
{
	anim_blend += frametime * anim_blend_rate;
	auto state = (AnimState *) fsm.currentState;
	auto anim = state.anim;
	auto rmanim = state.rmanim;
	qfa_set_clip_weight (anim,   0, (1 - anim_blend));
	qfa_set_clip_weight (rmanim, 0, (1 - anim_blend));
	qfa_set_clip_weight (anim,   1, anim_blend);
	qfa_set_clip_weight (rmanim, 1, anim_blend);

	//[self showStance];
	//string n = fsm.currentState.name;
	//auto p1 = Transform_GetWorldPosition (xform);
	//float len = stance_id == 13 ? stance_frac : -stance_frac;
	//auto d = Transform_Forward (xform);//rotated;
	//auto u = Transform_Up (xform);
	//auto p2 = p1 - len * d;
	//auto p3 = p2 + anim_blend * u;
	//auto c = n == "idle-walk-prep.R" ? '1 1 0 1'f : '0 1 1 1'f;
	//Gizmo_AddCapsule (p2, p3, 0.05, c);
	//Gizmo_AddSphere (p2 + 0.5 * u, 0.025, '1 1 1 1'f);
	//Gizmo_AddSphere (p2 + 1.0 * u, 0.05,  '1 1 1 1'f);
}

@end
