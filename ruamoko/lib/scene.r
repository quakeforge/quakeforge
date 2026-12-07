#include <scene.h>

scene_t Scene_NewScene (void) = #0;
void Scene_DeleteScene (scene_t scene) = #0;
entity_t Scene_CreateEntity (scene_t scene) = #0;
void Scene_DestroyEntity (entity_t ent) = #0;
void Scene_SetLighting (scene_t scene, lightingdata_t ldata) = #0;
void Scene_SetCamera (scene_t scene, entity_t ent) = #0;
int Scene_Entqueue (scene_t scene, string entqueue_name) = #0;

transform_t Entity_GetTransform (entity_t ent) = #0;
void Entity_SetModel (entity_t ent, model_t model) = #0;
model_t Entity_GetModel (entity_t ent) = #0;
void Entity_SetEntqueue (entity_t ent, int entqueue) = #0;
void Entity_SetSubmeshMask (entity_t ent, uint submesh_mask) = #0;
void Entity_SetShadowFlags (entity_t ent, bool noshadowcast,
							bool noshadowreceive, bool onlyshadows) = #0;
void Entity_SetSkin (entity_t ent, string skinname) = #0;
void Entity_SetTexture (entity_t ent, string skinname) = #0;
void Entity_SetTextureID (entity_t ent, uint texid) = #0;
int Entity_GetPoseMotors (entity_t ent, void *motors, double time) = #0;
animation_t *Entity_GetAnimation (entity_t ent) = #0;
void Entity_SetAnimation (entity_t ent, animation_t *anim) = #0;
void Entity_SetAnimstate (entity_t ent, animstate_t anim) = #0;

unsigned Transform_ChildCount (transform_t transform) = #0;
transform_t Transform_GetChild (transform_t transform,
                                 unsigned childIndex) = #0;
void Transform_SetParent (transform_t transform, transform_t parent) = #0;
transform_t Transform_GetParent (transform_t transform) = #0;
void Transform_SetTag (transform_t transform, unsigned tag) = #0;
unsigned Transform_GetTag (transform_t transform) = #0;
mat4x4 Transform_GetLocalMatrix (transform_t transform) = #0;
mat4x4 Transform_GetLocalInverse (transform_t transform) = #0;
mat4x4 Transform_GetWorldMatrix (transform_t transform) = #0;
mat4x4 Transform_GetWorldInverse (transform_t transform) = #0;
vec4 Transform_GetLocalPosition (transform_t transform) = #0;
void Transform_SetLocalPosition (transform_t transform, vec4 position) = #0;
vec4 Transform_GetLocalRotation (transform_t transform) = #0;
void Transform_SetLocalRotation (transform_t transform, vec4 rotation) = #0;
vec4 Transform_GetLocalScale (transform_t transform) = #0;
void Transform_SetLocalScale (transform_t transform, vec4 scale) = #0;
vec4 Transform_GetWorldPosition (transform_t transform) = #0;
void Transform_SetWorldPosition (transform_t transform, vec4 position) = #0;
vec4 Transform_GetWorldRotation (transform_t transform) = #0;
void Transform_SetWorldRotation (transform_t transform, vec4 rotation) = #0;
vec4 Transform_GetWorldScale (transform_t transform) = #0;
void Transform_SetLocalTransform (transform_t transform, vec4 scale,
								  vec4 rotation, vec4 position) = #0;
vec4 Transform_Forward (transform_t transform) = #0;
vec4 Transform_Right (transform_t transform) = #0;
vec4 Transform_Up (transform_t transform) = #0;

lightingdata_t Light_CreateLightingData (scene_t scene) = #0;
void Light_DestroyLightingData (lightingdata_t ldata) = #0;
void Light_ClearLights (lightingdata_t ldata) = #0;
void Light_AddLight (lightingdata_t ldata, light_t light, int style) = #0;
void Light_EnableSun (lightingdata_t ldata) = #0;

model_t Model_Load (string path) = #0;
model_t Model_LoadMesh (string name, msgbuf_t buffer) = #0;
void Model_Unload (model_t model) = #0;
string Model_Name (model_t model) = #0;
int Model_NumJoints (model_t model) = #0;
bool Model_GetJoints (model_t model, void *joints) = #0;
bool Model_GetPoseJoints (model_t model, void *joints) = #0;
mat2x3 Model_GetPoseBounds (model_t model) = #0;
int Model_NumClips (model_t model) = #0;
bool Model_GetInverseMotors (model_t model, void *motors) = #0;
clipinfo_t Model_GetClipInfo (model_t model, uint clip) = #0;
void *Model_GetChannelInfo (model_t model, void *data) = #0;
void *Model_GetFrameData (model_t model, uint clip, void *data) = #0;

bool qfa_extract_root_motion (model_t model) = #0;
cliphandle_t qfa_find_clip (string name) = #0;
float qfa_clip_duration (cliphandle_t clip) = #0;
armhandle_t qfa_find_armature (string name) = #0;
animstate_t qfa_create_animation (cliphandle_t *clips, uint num_clips,
								  cliphandle_t *evclips, uint num_evclips,
								  int create_weights,
								  armhandle_t armature) = #0;
void qfa_free_animation (animstate_t anim) = #0;
void qfa_update_anim (animstate_t anim, float dt) = #0;
void qfa_reset_anim (animstate_t anim) = #0;
void qfa_set_anim_clip (animstate_t anim, uint slot, cliphandle_t clip) = #0;
void qfa_set_clip_weight (animstate_t anim, uint clip, float weight) = #0;
void qfa_set_clip_time_scale (animstate_t anim, uint clip,
							  float time_scale) = #0;
void qfa_set_clip_loop (animstate_t anim, uint clip, bool loop) = #0;
void qfa_set_clip_disabled (animstate_t anim, uint clip, bool disabled) = #0;
void qfa_set_clip_frozen (animstate_t anim, uint clip, bool frozen) = #0;
float qfa_get_clip_endtime (animstate_t anim, uint clip) = #0;
void qfa_set_clip_endtime (animstate_t anim, uint clip, float endtime) = #0;
float qfa_get_clip_duration (animstate_t anim, uint clip) = #0;
void qfa_get_pose_motors (animstate_t anim, void *motors) = #0;
mat2x3 qfa_get_pose_bounds (animstate_t anim) = #0;//FIXME ent_aabb_t
qfa_event_t *qfa_get_events (animstate_t anim, int *num_events) = #0;//FIXME ug
qfa_event_t *qfa_find_event (animstate_t anim, int eventid) = #0;//FIXME ug
