#ifndef __QF_Vulkan_render_h
#define __QF_Vulkan_render_h

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <vulkan/vulkan.h>

#include "QF/cexpr.h"
#include "QF/simd/types.h"

#ifndef __QFCC__
#include "QF/darray.h"
#include "QF/pqueue.h"
#include "QF/Vulkan/command.h"
#endif

typedef struct qfv_output_s {
	VkExtent2D  extent;
	VkImage     image;		// only if owned
	VkImageView view;
	VkFormat    format;
	uint32_t    frames;
	VkImageView *view_list;	// per frame
	VkImageLayout finalLayout;
} qfv_output_t;

typedef struct qfv_reference_s {
	const char *name;
	int         line;
} qfv_reference_t;

typedef struct qfv_descriptorsetlayoutinfo_s {
	const char *name;
	VkDescriptorSetLayoutCreateFlags flags;
	uint32_t    num_bindings;
	VkDescriptorSetLayoutBinding *bindings;
	VkDescriptorSetLayout setLayout;
} qfv_descriptorsetlayoutinfo_t;

typedef enum qfv_type_t : uint32_t {
	qfv_float,
	qfv_int,
	qfv_uint,
	qfv_vec2,
	qfv_vec3,
	qfv_vec4,
	qfv_ivec2,
	qfv_ivec3,
	qfv_ivec4,
	qfv_uvec2,
	qfv_uvec3,
	qfv_uvec4,
	qfv_mat4,
	qfv_ptr,
} qfv_type_t;

extern const uint32_t qfv_pc_type_sizes[];

typedef struct qfv_pushconstantinfo_s {
	const char *name;
	int         line;
	qfv_type_t  type;
	uint32_t    offset;
	uint32_t    size;
} qfv_pushconstantinfo_t;

typedef struct qfv_pushconstantrangeinfo_s {
	VkShaderStageFlags stageFlags;
	uint32_t    num_pushconstants;
	qfv_pushconstantinfo_t *pushconstants;
} qfv_pushconstantrangeinfo_t;

typedef struct qfv_layoutinfo_s {
	const char *name;
	uint32_t    num_sets;
	qfv_reference_t *sets;
	uint32_t    num_pushconstantranges;
	qfv_pushconstantrangeinfo_t *pushconstantranges;
	VkPipelineLayout layout;
} qfv_layoutinfo_t;

typedef struct qfv_imageinfo_s {
	const char *name;
	VkImageCreateFlags flags;
	VkImageType imageType;
	VkFormat    format;
	VkExtent3D  extent;
	uint32_t    mipLevels;
	uint32_t    arrayLayers;
	VkSampleCountFlagBits samples;
	VkImageTiling tiling;
	VkImageUsageFlags usage;
	VkImageLayout initialLayout;
	uint32_t    object;
} qfv_imageinfo_t;

typedef struct qfv_imageviewinfo_s {
	const char *name;
	VkImageViewCreateFlags flags;
	qfv_reference_t image;
	VkImageViewType viewType;
	VkFormat    format;
	VkComponentMapping components;
	VkImageSubresourceRange subresourceRange;
	uint32_t    object;
} qfv_imageviewinfo_t;

typedef struct qfv_bufferinfo_s {
	const char *name;
	VkBufferCreateFlags flags;
	VkDeviceSize size;
	VkBufferUsageFlags usage;
	VkSharingMode sharingMode;
	bool        perframe;
	uint32_t    object;
} qfv_bufferinfo_t;

typedef struct qfv_bufferviewinfo_s {
	const char *name;
	VkBufferViewCreateFlags flags;
	qfv_reference_t buffer;
	VkFormat    format;
	VkDeviceSize offset;
	VkDeviceSize range;
	uint32_t    object;
} qfv_bufferviewinfo_t;

typedef struct qfv_dependencymask_s {
	VkPipelineStageFlags2 stage;
	VkAccessFlags2 access;
} qfv_dependencymask_t;

typedef struct qfv_dependencyinfo_s {
	const char *name;
	int         line;
	qfv_dependencymask_t src;
	qfv_dependencymask_t dst;
	VkDependencyFlags flags;
} qfv_dependencyinfo_t;

typedef struct qfv_attachmentinfo_s {
	const char *name;
	int         line;
	uint32_t    index;
	struct set_s *specified;
	VkAttachmentDescriptionFlags flags;
	VkFormat    format;
	VkSampleCountFlagBits samples;
	VkAttachmentLoadOp loadOp;
	VkAttachmentStoreOp storeOp;
	VkAttachmentLoadOp stencilLoadOp;
	VkAttachmentStoreOp stencilStoreOp;
	VkImageLayout initialLayout;
	VkImageLayout finalLayout;
	VkClearValue clearValue;
	qfv_reference_t view;
	const char *external;
} qfv_attachmentinfo_t;

typedef struct qfv_taskinfo_s {
	const char *name;
	exprfunc_t *func;
	const exprval_t **params;
	void       *param_data;
} qfv_taskinfo_t;

typedef struct qfv_attachmentrefinfo_s {
	const char *name;
	int         line;
	VkImageLayout layout;
	VkPipelineColorBlendAttachmentState blend;
	VkImageAspectFlags aspectMask;
} qfv_attachmentrefinfo_t;

typedef struct qfv_attachmentsetinfo_s {
	uint32_t     num_input;
	qfv_attachmentrefinfo_t *input;
	uint32_t     num_color;
	qfv_attachmentrefinfo_t *color;
	qfv_attachmentrefinfo_t *resolve;
	qfv_attachmentrefinfo_t *depth;
	uint32_t     num_preserve;
	qfv_reference_t *preserve;
} qfv_attachmentsetinfo_t;

typedef struct qfv_pipelineinfo_s {
	vec4f_t     color;
	const char *name;
	int         line;
	bool        disabled;
	uint32_t    num_tasks;
	qfv_taskinfo_t *tasks;

	VkPipelineCreateFlags flags;
	VkPipelineShaderStageCreateInfo *compute_stage;
	uint32_t    dispatch[3];

	uint32_t    num_graph_stages;
	const VkPipelineShaderStageCreateInfo *graph_stages;
	const VkPipelineVertexInputStateCreateInfo *vertexInput;
	const VkPipelineInputAssemblyStateCreateInfo *inputAssembly;
	const VkPipelineTessellationStateCreateInfo *tessellation;
	const VkPipelineViewportStateCreateInfo *viewport;
	const VkPipelineRasterizationStateCreateInfo *rasterization;
	const VkPipelineMultisampleStateCreateInfo *multisample;
	const VkPipelineDepthStencilStateCreateInfo *depthStencil;
	const VkPipelineColorBlendStateCreateInfo *colorBlend;
	const VkPipelineDynamicStateCreateInfo *dynamic;
	qfv_reference_t layout;
} qfv_pipelineinfo_t;

typedef struct qfv_subpassinfo_s {
	vec4f_t     color;
	const char *name;
	int         line;
	uint32_t    num_dependencies;
	uint32_t    viewMask;
	qfv_dependencyinfo_t *dependencies;
	qfv_attachmentsetinfo_t *attachments;
	qfv_pipelineinfo_t *base_pipeline;
	qfv_pipelineinfo_t *pipelines;
	uint32_t    num_pipelines;
	uint32_t    subpass_input;	// valid only if attachments.num_input > 0
} qfv_subpassinfo_t;

typedef struct qfv_framebufferinfo_s {
	qfv_attachmentinfo_t *attachments;
	uint32_t    num_attachments;
	uint32_t    width;
	uint32_t    height;
	uint32_t    layers;
	uint32_t    use_index;
	qfv_reference_t use;
	const char *name;
} qfv_framebufferinfo_t;

typedef struct qfv_renderpassinfo_s {
	vec4f_t     color;
	const char *name;
	void       *pNext;
	qfv_framebufferinfo_t framebuffer;
	uint32_t    viewMask;				// default for subpasses
	uint32_t    num_subpasses;
	qfv_subpassinfo_t *subpasses;
	qfv_reference_t output;
	uint32_t    num_correlated_views;
	uint32_t   *correlated_views;
} qfv_renderpassinfo_t;

typedef struct qfv_computeinfo_s {
	vec4f_t     color;
	const char *name;

	uint32_t    num_pipelines;
	qfv_pipelineinfo_t *pipelines;
} qfv_computeinfo_t;

typedef struct qfv_renderinfo_s {
	vec4f_t     color;
	const char *name;

	uint32_t    num_renderpasses;
	qfv_renderpassinfo_t *renderpasses;
} qfv_renderinfo_t;

typedef struct qfv_processinfo_s {
	vec4f_t     color;
	const char *name;

	uint32_t    num_tasks;
	qfv_taskinfo_t *tasks;
} qfv_processinfo_t;

typedef struct qfv_stepinfo_s {
	vec4f_t     color;
	const char *name;
	int         line;

	uint32_t     num_dependencies;
	qfv_reference_t *dependencies;

	qfv_renderinfo_t *render_template;
	qfv_renderinfo_t *render;
	qfv_computeinfo_t *compute;
	qfv_processinfo_t *process;
	qfv_taskinfo_t *init;
} qfv_stepinfo_t;

typedef struct qfv_jobinfo_s {
	vec4f_t     color;
	const char *name;
	int         line;

	// not actual push constants, but used for job-specific blackboard vars
	qfv_pushconstantinfo_t *vars;
	uint32_t     num_vars;
	uint32_t     num_steps;
	qfv_stepinfo_t *steps;
} qfv_jobinfo_t;

typedef struct qfv_stepenum_s {
	const char *name;
	int         line;
	uint32_t    index;
} qfv_stepenum_t;

typedef struct qfv_jobenum_s {
	const char *name;
	int         line;

	uint32_t     num_steps;
	qfv_stepenum_t *steps;
} qfv_jobenum_t;

typedef struct qfv_jobstepenum_s {
	struct memsuper_s *memsuper;
	struct plitem_s *plitem;

	uint32_t     num_jobs;
	qfv_jobenum_t *jobs;
} qfv_jobstepenum_t;

typedef struct qfv_texinfo_s {
	const char *name;
	int         line;
	uint32_t    texid;
	qfv_reference_t image;
	qfv_reference_t view;
	qfv_reference_t sampler;
} qfv_texinfo_t;

typedef struct qfv_resourceinfo_s {
	uint32_t    num_images;
	uint32_t    num_imageviews;
	qfv_imageinfo_t *images;
	qfv_imageviewinfo_t *imageviews;
	uint32_t    num_buffers;
	uint32_t    num_bufferviews;
	qfv_bufferinfo_t *buffers;
	qfv_bufferviewinfo_t *bufferviews;
	uint32_t    num_textures;
	qfv_texinfo_t *textures;
} qfv_resourceinfo_t;

typedef struct qfv_graphinfo_s {
	struct memsuper_s *memsuper;

	struct plitem_s *plitem;
	uint32_t     num_jobs;
	qfv_jobinfo_t *jobs;

	uint32_t    num_images;
	uint32_t    num_imageviews;
	qfv_imageinfo_t *images;
	qfv_imageviewinfo_t *imageviews;

	qfv_resourceinfo_t resources;

	// shared framebuffer resources
	qfv_framebufferinfo_t *framebuffers;
	uint32_t    num_framebuffers;

	uint32_t    num_splayouts;	// subpass input layouts
	uint32_t    num_dslayouts;	// does not include subpass input layouts
	qfv_descriptorsetlayoutinfo_t *dslayouts;//modified to include spi layouts

	qfv_taskinfo_t *newscene_tasks;
	uint32_t    newscene_num_tasks;
	uint32_t    init_num_tasks;
	qfv_taskinfo_t *init_tasks;
} qfv_graphinfo_t;

typedef struct qfv_samplercreateinfo_s {
	const char *name;
	VkSamplerCreateFlags flags;
	VkFilter    magFilter;
	VkFilter    minFilter;
	VkSamplerMipmapMode mipmapMode;
	VkSamplerAddressMode addressModeU;
	VkSamplerAddressMode addressModeV;
	VkSamplerAddressMode addressModeW;
	float       mipLodBias;
	VkBool32    anisotropyEnable;
	float       maxAnisotropy;
	VkBool32    compareEnable;
	VkCompareOp compareOp;
	float       minLod;
	float       maxLod;
	VkBorderColor borderColor;
	VkBool32    unnormalizedCoordinates;
	VkSampler   sampler;
} qfv_samplercreateinfo_t;

typedef struct qfv_samplerinfo_s {
	struct memsuper_s *memsuper;

	struct plitem_s *plitem;
	qfv_samplercreateinfo_t *samplers;
	uint32_t    num_samplers;
} qfv_samplerinfo_t;

typedef struct qfv_entqueueinfo_s {
	struct memsuper_s *memsuper;
	struct plitem_s *plitem;
	const char **queue_names;
	uint32_t    num_queues;
} qfv_entqueueinfo_t;

typedef enum qfv_texturetype_t {
	qft_unknown,
	qft_envmap,
} qfv_texturetype_t;

typedef struct qfv_textureinfo_s {
	struct memsuper_s *memsuper;
	struct plitem_s *plitem;
	qfv_imageinfo_t image;
	//qfv_imageviewinfo_t view;
	qfv_samplercreateinfo_t sampler;
	const char **layer_files;
	uint32_t    num_layers;
	qfv_texturetype_t type;
} qfv_textureinfo_t;

typedef struct qfv_atlasinfo_s {
	struct memsuper_s *memsuper;
	qfv_imageinfo_t image;
	qfv_imageviewinfo_t view;
	qfv_samplercreateinfo_t sampler;
	qfv_bufferinfo_t buffer;
	qfv_bufferviewinfo_t bufferview;
} qfv_atlasinfo_t;

#ifndef __QFCC__

typedef struct hashtab_s hashtab_t;
typedef struct vulkan_ctx_s vulkan_ctx_t;
typedef struct scene_s scene_t;
typedef struct imui_ctx_s imui_ctx_t;
typedef struct qfv_dsmanager_s qfv_dsmanager_t;
typedef struct qfv_resobj_s qfv_resobj_t;
typedef struct dstring_s dstring_t;
typedef struct qfv_resource_s qfv_resource_t;
typedef struct plitem_s plitem_t;
typedef struct tex_s tex_t;

typedef struct qfv_resourcearray_s {
	qfv_resource_t *array;
	uint32_t    active;
	uint32_t    count;
} qfv_resourcearray_t;

typedef struct qfv_time_s {
	int64_t     cur_time;
	int64_t     min_time;
	int64_t     max_time;
} qfv_time_t;

typedef struct qfv_label_s {
	vec4f_t     color;
	uint32_t    color32;
	uint32_t    name_len;
	const char *name;
} qfv_label_t;

typedef struct qfv_pipeline_s {
	qfv_label_t label;
	bool        disabled;
	bool        pre_memory_barrier;
	bool        post_memory_barrier;
	VkPipelineBindPoint bindPoint;
	vec4u_t     dispatch;
	VkPipeline  pipeline;
	VkPipelineLayout layout;

	VkViewport  viewport;
	VkRect2D    scissor;
	uint32_t    num_indices;
	uint32_t   *ds_indices;

	uint32_t    first_push_constant;
	uint32_t    num_push_constants;

	uint32_t    task_count;
	qfv_taskinfo_t *tasks;
	qfv_time_t *task_times;

	VkMemoryBarrier2 pre_mb;
	VkMemoryBarrier2 post_mb;
} qfv_pipeline_t;

typedef struct qfv_subpass_s {
	qfv_label_t label;
	VkCommandBufferInheritanceInfo inherit;
	VkCommandBufferBeginInfo beginInfo;
	uint32_t    call_count;
	uint32_t    pipeline_count;
	qfv_pipeline_t *pipelines;
	uint32_t    frame_index;	// valid only if num_inputs > 0
	uint32_t    num_inputs;
	uint32_t   *input_indices;	// valid only if num_inputs > 0
} qfv_subpass_t;

typedef struct qfv_subpassinput_s {
	uint64_t    update_frame;
	VkDescriptorSet set;
} qfv_subpassinput_t;

typedef struct qfv_framebuffer_s {
	const char *name;
	VkExtent2D  extent;
	uint32_t    layers;
	uint32_t    num_attachments;
	VkImageView *views;
	uint64_t    update_frame;
} qfv_framebuffer_t;

typedef struct qfv_renderpass_s {
	qfv_label_t label;		// for debugging
	vulkan_ctx_t *vulkan_ctx;

	VkRenderPassBeginInfo beginInfo;
	VkSubpassContents subpassContents;

	uint32_t    subpass_count;
	qfv_subpass_t *subpasses;

	qfv_framebuffer_t framebuffer;
	qfv_framebufferinfo_t *framebufferinfo;
	VkImageView output;
	qfv_reference_t outputref;

	qfv_resourcearray_t resources;
} qfv_renderpass_t;

typedef struct qfv_render_s {
	qfv_label_t label;
	qfv_renderpass_t *active;
	qfv_renderpass_t *renderpasses;
	uint32_t    num_renderpasses;
	qfv_output_t output;
} qfv_render_t;

typedef struct qfv_compute_s {
	qfv_label_t label;
	qfv_pipeline_t *pipelines;
	uint32_t    pipeline_count;
} qfv_compute_t;

typedef struct qfv_process_s {
	qfv_label_t label;
	qfv_taskinfo_t *tasks;
	qfv_time_t *task_times;
	uint32_t    task_count;
} qfv_process_t;

typedef struct qfv_step_s {
	qfv_label_t label;
	qfv_render_t *render;
	qfv_compute_t *compute;
	qfv_process_t *process;
	qfv_taskinfo_t *init;
	void       *data;
	qfv_time_t  time;
	qfv_stepinfo_t *step_info;
} qfv_step_t;

typedef struct qfv_blackboard_s {
	byte       *data;
	hashtab_t  *symbols;
	qfv_push_constants_t *push_constants;
	uint32_t   *layout_start;
	uint32_t   *layout_count;
} qfv_blackboard_t;

typedef struct qfv_job_s {
	qfv_label_t label;
	uint32_t    num_steps;
	qfv_step_t *steps;
	qfv_time_t  time;
	int64_t     start_time;

	qfv_blackboard_t blackboard;
	qfv_cmdbufferset_t commands;
} qfv_job_t;

typedef void (*qfv_initfunc_f) (exprctx_t *ectx);
typedef struct qfv_initfuncset_s
	DARRAY_TYPE (qfv_initfunc_f) qfv_initfuncset_t;

typedef struct qfv_graph_s {
	qfv_label_t label;

	uint32_t    num_renderpasses;
	uint32_t    num_pipelines;
	uint32_t    num_layouts;
	uint32_t    num_jobs;
	qfv_job_t  *jobs;
	qfv_step_t *steps;	// all steps in all jobs
	VkRenderPass *renderpasses;
	VkPipeline *pipelines;
	VkPipelineLayout *layouts;
	qfv_dsmanager_t **dsmanager;
	uint32_t    num_dsmanagers;
	uint32_t    num_framebuffers;
	qfv_framebuffer_t *framebuffers;
	qfv_resourcearray_t *framebuffer_resources;

	qfv_resource_t *resources;

	qfv_taskinfo_t *newscene_tasks;
	qfv_time_t *newscene_times;
	qfv_taskinfo_t *init_tasks;
	qfv_time_t *init_times;
	uint32_t    newscene_task_count;
	uint32_t    init_task_count;
	qfv_initfuncset_t startup_funcs;
	qfv_initfuncset_t shutdown_funcs;
	qfv_initfuncset_t clearstate_funcs;
} qfv_graph_t;

typedef struct qfv_renderframe_s {
	VkFence     fence;
	VkSemaphore renderDoneSemaphore;
	qfv_subpassinput_t *subpass_inputs;
	VkDescriptorSet *descriptor_sets;
	qfv_cmdpoolmgr_t render_cmdpool;
	qfv_cmdpoolmgr_t output_cmdpool;
	qfv_cmdpoolmgr_t *active_pool;
	qftVkCtx_t *qftVkCtx;
} qfv_renderframe_t;

typedef struct qfv_delete_s {
	qfv_resource_t *resources;
	bool        free_resources;//FIXME kinda ick
	VkFramebuffer framebuffer;
	VkSemaphore semaphore;
	VkImageView image_view;
	VkSwapchainKHR swapchain;
	uint64_t    deletion_frame;
} qfv_delete_t;

typedef struct qfv_renderframeset_s
	DARRAY_TYPE (qfv_renderframe_t) qfv_renderframeset_t;
typedef struct qfv_attachmentinfoset_s
	DARRAY_TYPE (qfv_attachmentinfo_t *) qfv_attachmentinfoset_t;
typedef struct qfv_deletequeue_s
	PQUEUE_TYPE (qfv_delete_t) qfv_deletequeue_t;

typedef struct qfv_renderctx_s {
	struct hashctx_s *hashctx;
	exprtab_t   task_functions;
	qfv_attachmentinfoset_t external_attachments;
	qfv_graphinfo_t *graphinfo;
	qfv_samplerinfo_t *samplerinfo;
	qfv_entqueueinfo_t *entqueueinfo;
	qfv_jobstepenum_t *jobstepenum;
	qfv_graph_t  *graph;
	qfv_blackboard_t blackboard;
	qfv_renderframeset_t frames;
	qfv_deletequeue_t deletion_queue;
	int64_t     size_time;
	struct qfv_renderdebug_s *debug;

	int         entqueue_count;
	exprtab_t   entqueue_symtab;
	exprenum_t  entqueue_enum;
	exprtype_t  entqueue_type;

	exprtab_t   job_symtab;
	exprenum_t  job_enum;
	exprtype_t  job_type;
	exprtab_t   step_symtab;
	exprenum_t  step_enum;
	exprtype_t  step_type;
} qfv_renderctx_t;

typedef struct qfv_taskctx_s {
	vulkan_ctx_t *ctx;
	struct memsuper_s *memsuper;
	qfv_graph_t *graph;
	qfv_job_t *job;
	qfv_step_t *step;
	qfv_stepinfo_t *stepinfo;
	qfv_renderframe_t *frame;
	qfv_pipeline_t *pipeline;
	qfv_renderpass_t *renderpass;
	qfv_subpass_t *subpass;
	VkCommandBuffer cmd;
	void       *data;
} qfv_taskctx_t;

extern exprtype_t *qfv_stepref_param[];

#define QFV_REND_INLINE GNU89INLINE inline

VkCommandBuffer QFV_GetCmdBuffer (vulkan_ctx_t *ctx, bool secondary);
void QFV_AppendCmdBuffer (qfv_job_t *job, VkCommandBuffer cmd);

void QFV_RunRenderPassCmd (VkCommandBuffer cmd, qfv_taskctx_t *taskctx,
						   qfv_renderpass_t *renderpass);
void QFV_RunRenderPass (qfv_taskctx_t *taskctx, qfv_renderpass_t *renderpass,
						uint32_t width, uint32_t height);
void QFV_RunRenderJob (vulkan_ctx_t *ctx, qfv_job_t *job, VkCommandBuffer cmd);
void QFV_LoadRenderInfo (vulkan_ctx_t *ctx, struct plitem_s *item);
void QFV_LoadSamplerInfo (vulkan_ctx_t *ctx, struct plitem_s *item);
void QFV_LoadEntqueueInfo (vulkan_ctx_t *ctx, struct plitem_s *item);
uint32_t QFV_GetDSIndex (vulkan_ctx_t *ctx, const char *name);
void QFV_SetDescriptorSet (vulkan_ctx_t *ctx, uint32_t frame,
						   uint32_t ds_index, VkDescriptorSet set);
void QFV_BuildRender (vulkan_ctx_t *ctx, dstring_t *cache_data);
void QFV_Render_Init (vulkan_ctx_t *ctx);
void QFV_Render_Run_Init (vulkan_ctx_t *ctx);
void QFV_Render_Run_Startup (vulkan_ctx_t *ctx);
void QFV_Render_Run_ClearState (vulkan_ctx_t *ctx);
void QFV_Render_Shutdown (vulkan_ctx_t *ctx);
void QFV_Render_AddTasks (vulkan_ctx_t *ctx, exprsym_t *task_sys);
void QFV_Render_AddStartup (vulkan_ctx_t *ctx, qfv_initfunc_f func);
void QFV_Render_AddShutdown (vulkan_ctx_t *ctx, qfv_initfunc_f func);
void QFV_Render_AddClearState (vulkan_ctx_t *ctx, qfv_initfunc_f func);
void QFV_Render_AddAttachments (vulkan_ctx_t *ctx,
								uint32_t num_attachments,
		                        qfv_attachmentinfo_t **attachments);

void QFV_UpdateViewportScissor (qfv_render_t *render,
								const qfv_output_t *output);
void QFV_DestroyFramebuffer (vulkan_ctx_t *ctx, qfv_renderpass_t *rp);
void QFV_CreateFramebuffer (vulkan_ctx_t *ctx, qfv_renderpass_t *rp,
							VkExtent2D extent);

void QFV_QueueSwapchainDelete (vulkan_ctx_t *ctx, VkSwapchainKHR swapchain);
void QFV_QueueResourceDelete (vulkan_ctx_t *ctx, qfv_resource_t *res,
							  bool free_res);
void QFV_QueueImageViewDelete (vulkan_ctx_t *ctx, VkImageView view);
void QFV_QueueFramebufferDelete (vulkan_ctx_t *ctx, VkFramebuffer framebuffer);

qfv_imageinfo_t qfv_tex_imageinfo (const char *name, bool mips,
								   const tex_t *tex) __attribute__((pure));
void qfv_setup_image_obj (qfv_resobj_t *image, const qfv_imageinfo_t *img);
void qfv_setup_imageview_obj (qfv_resobj_t *image_view,
		                      const qfv_resobj_t *image,
							  const qfv_imageinfo_t *img,
							  const qfv_imageviewinfo_t *imgview);
void qfv_setup_buffer_obj (qfv_resobj_t *buffer, const qfv_bufferinfo_t *buf);
void qfv_setup_bufferview_obj (qfv_resobj_t *bufferview, qfv_bufferinfo_t *b,
		                       const qfv_bufferviewinfo_t *bv);

QFV_REND_INLINE void qfv_resourcearray_next (qfv_resourcearray_t *array);

qfv_dsmanager_t *QFV_Render_DSManager (vulkan_ctx_t *ctx, const char *setName)
	__attribute__((pure));
void QFV_CreateSampler (vulkan_ctx_t *ctx, qfv_samplercreateinfo_t *sampler);
VkSampler QFV_Render_Sampler (vulkan_ctx_t *ctx, const char *name);

qfv_framebufferinfo_t *QFV_FindFramebufferInfo (vulkan_ctx_t *ctx,
												const qfv_reference_t *ref,
												const char *rpname)
	__attribute__((pure));
qfv_bufferinfo_t *QFV_FindBufferInfo (vulkan_ctx_t *ctx, const char *name)
	__attribute__((pure));
VkBuffer QFV_GetBuffer (vulkan_ctx_t *ctx, qfv_bufferinfo_t *buffer_info)
	__attribute__((pure));
qfv_imageinfo_t *QFV_FindImageInfo (vulkan_ctx_t *ctx, const char *name)
	__attribute__((pure));
VkImage QFV_GetImage (vulkan_ctx_t *ctx, qfv_imageinfo_t *image_info)
	__attribute__((pure));
qfv_imageviewinfo_t *QFV_FindImageViewInfo (vulkan_ctx_t *ctx, const char *name)
	__attribute__((pure));
VkImageView QFV_GetImageView (vulkan_ctx_t *ctx, qfv_imageviewinfo_t *view_info)
	__attribute__((pure));
VkDeviceAddress QFV_GetBufferAddress (vulkan_ctx_t *ctx,
									  const char *name, uint32_t frame)
	__attribute__((pure));
VkDeviceAddress QFV_GetBufferOffset (vulkan_ctx_t *ctx,
									 const char *name, uint32_t frame)
	__attribute__((pure));
VkDeviceSize QFV_GetBufferSize (vulkan_ctx_t *ctx, const char *name)
	__attribute__((pure));
void QFV_UpdateBuffer (vulkan_ctx_t *ctx, const char *name, uint32_t offset,
					   void *data, uint32_t size);

void QFV_SetJobBlackboardVar (qfv_job_t *job, const char *var_name,
							  const void *var_data);
void QFV_SetBlackboardVar (vulkan_ctx_t *ctx, const char *var_name,
							  const void *var_data);
void *QFV_GetJobBlackboardVar (qfv_job_t *job, const char *name);
void *QFV_GetBlackboardVar (vulkan_ctx_t *ctx, const char *name);
void QFV_PushBlackboard (vulkan_ctx_t *ctx, VkCommandBuffer cmd,
						 qfv_pipeline_t *pipeline);
void QFV_BindDescriptors (vulkan_ctx_t *ctx, VkCommandBuffer cmd,
						  qfv_pipeline_t *pipeline);

qfv_job_t *QFV_FindJob (const char *name, qfv_graph_t *graph) __attribute__((pure));
qfv_step_t *QFV_GetStep (const exprval_t *param, qfv_graph_t *graph) __attribute__((pure));
qfv_step_t *QFV_FindStep (const char *name, qfv_job_t *job)
	__attribute__((pure));
qfv_resobj_t *QFV_FindResource (vulkan_ctx_t *ctx, const char *name,
								qfv_renderpass_t *rp) __attribute__((pure));

void QFV_Render_NewScene (scene_t *scene, vulkan_ctx_t *ctx);

void QFV_Render_UI (vulkan_ctx_t *ctx, imui_ctx_t *imui_ctx);
imui_ctx_t *QFV_Render_UI_Context (vulkan_ctx_t *ctx) __attribute__((pure));
void QFV_Render_Menu (vulkan_ctx_t *ctx, imui_ctx_t *imui_ctx);
void QFV_Render_UI_Shutdown (vulkan_ctx_t *ctx);

qfv_textureinfo_t *QFV_Render_TextureInfo (vulkan_ctx_t *ctx, plitem_t *info);

#undef QFV_REND_INLINE
#ifndef IMPLEMENT_QFV_REND_Funcs
#define QFV_REND_INLINE GNU89INLINE inline
#else
#define QFV_REND_INLINE VISIBLE
#endif
QFV_REND_INLINE void
qfv_resourcearray_next (qfv_resourcearray_t *array)
{
	array->active = (array->active + 1 >= array->count) ? 0 : array->active + 1;
}

#endif//__QFCC__

#endif//__QF_Vulkan_render_h
