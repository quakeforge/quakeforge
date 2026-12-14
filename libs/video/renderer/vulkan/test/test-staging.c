#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "QF/backtrace.h"
#include "QF/va.h"

#include "QF/Vulkan/qf_vid.h"
#include "QF/Vulkan/device.h"
#include "QF/Vulkan/instance.h"
#include "QF/Vulkan/staging.h"

#define VA_CTX_COUNT 64

void *stage_memory;

static VkResult VKAPI_CALL
vkMapMemory (VkDevice device, VkDeviceMemory memory,
			 VkDeviceSize offset, VkDeviceSize size, VkMemoryMapFlags flags,
			 void **data)
{
	char       *buf = calloc (1, size);
	stage_memory = buf;
	*data = buf;
	return VK_SUCCESS;
}

static VkResult VKAPI_CALL
vkBindBufferMemory (VkDevice device, VkBuffer buffer, VkDeviceMemory memory,
					VkDeviceSize offset)
{
	return VK_SUCCESS;
}

static VkDeviceAddress VKAPI_CALL
vkGetBufferDeviceAddress (VkDevice device,
						  const VkBufferDeviceAddressInfo *pInfo)
{
	return 0;
}

static VkResult VKAPI_CALL
vkCreateBuffer (VkDevice device, const VkBufferCreateInfo *cinfo,
				const VkAllocationCallbacks *allocator, VkBuffer *buffer)
{
	*buffer = 0;
	return VK_SUCCESS;
}

static void VKAPI_CALL
vkGetBufferMemoryRequirements (VkDevice device, VkBuffer buffer,
							   VkMemoryRequirements *requirements)
{
	*requirements = (VkMemoryRequirements) {
		.size = 1024,
		.alignment = 16,
		.memoryTypeBits = 0x7,
	};
}

static VkResult VKAPI_CALL
vkAllocateMemory (VkDevice device, const VkMemoryAllocateInfo *pAllocateInfo,
				  const VkAllocationCallbacks *pAllocator,
				  VkDeviceMemory *pMemory)
{
	*pMemory = malloc (pAllocateInfo->allocationSize);
	return 0;
}

static VkResult VKAPI_CALL
vkAllocateCommandBuffers (VkDevice device,
						  const VkCommandBufferAllocateInfo *info,
						  VkCommandBuffer *buffers)
{
	static size_t cmdBuffer = 0;

	for (uint32_t i = 0; i < info->commandBufferCount; i++) {
		buffers[i] = (VkCommandBuffer) ++cmdBuffer;
	}
	return VK_SUCCESS;
}

static VkResult VKAPI_CALL
vkCreateFence (VkDevice device, const VkFenceCreateInfo *info,
			   const VkAllocationCallbacks *allocator, VkFence *fence)
{
	int       *f = malloc (sizeof (int));
	*f = info->flags & VK_FENCE_CREATE_SIGNALED_BIT ? 1 : 0;
	*(int **)fence = f;
	return VK_SUCCESS;
}

int wait_count = 0;

static VkResult VKAPI_CALL
vkWaitForFences (VkDevice device, uint32_t fenceCount, const VkFence *fences,
				 VkBool32 waitAll, uint64_t timeout)
{
	for (uint32_t i = 0; i < fenceCount; i++) {
		int        *f = (int *) (intptr_t) fences[i];
		if (*f) {
			wait_count++;
		}
		*f = 0;
	}
	return VK_SUCCESS;
}

static VkResult VKAPI_CALL
vkResetFences (VkDevice device, uint32_t fenceCount, const VkFence *fences)
{
	for (uint32_t i = 0; i < fenceCount; i++) {
		int        *f = (int *) (intptr_t) fences[i];
		*f = 0;
	}
	return VK_SUCCESS;
}

static VkResult VKAPI_CALL
vkGetFenceStatus (VkDevice device, VkFence fence)
{
	int        *f = (int *) (intptr_t) fence;
	return *f ? VK_SUCCESS : VK_NOT_READY;
}

static VkResult VKAPI_CALL
vkResetCommandBuffer (VkCommandBuffer buffer, VkCommandBufferResetFlags flags)
{
	return VK_SUCCESS;
}

static VkResult VKAPI_CALL
vkBeginCommandBuffer (VkCommandBuffer buffer,
					  const VkCommandBufferBeginInfo *info)
{
	return VK_SUCCESS;
}

static VkResult VKAPI_CALL
vkEndCommandBuffer (VkCommandBuffer buffer)
{
	return VK_SUCCESS;
}

static VkResult VKAPI_CALL
vkFlushMappedMemoryRanges (VkDevice device, uint32_t count,
						   const VkMappedMemoryRange *ranges)
{
	return VK_SUCCESS;
}

static VkResult VKAPI_CALL
vkQueueSubmit (VkQueue queue, uint32_t count, const VkSubmitInfo *submits,
			   VkFence fence)
{
	int        *f = (int *) (intptr_t) fence;
	*f = 1;
	return VK_SUCCESS;
}

qfv_devfuncs_t dfuncs = {
	.vkCreateBuffer = vkCreateBuffer,
	.vkGetBufferMemoryRequirements = vkGetBufferMemoryRequirements,
	.vkAllocateMemory = vkAllocateMemory,
	.vkMapMemory = vkMapMemory,
	.vkBindBufferMemory = vkBindBufferMemory,
	.vkGetBufferDeviceAddress = vkGetBufferDeviceAddress,
	.vkAllocateCommandBuffers = vkAllocateCommandBuffers,
	.vkCreateFence = vkCreateFence,
	.vkWaitForFences = vkWaitForFences,
	.vkResetFences = vkResetFences,
	.vkGetFenceStatus = vkGetFenceStatus,
	.vkResetCommandBuffer = vkResetCommandBuffer,
	.vkBeginCommandBuffer = vkBeginCommandBuffer,
	.vkEndCommandBuffer = vkEndCommandBuffer,
	.vkFlushMappedMemoryRanges = vkFlushMappedMemoryRanges,
	.vkQueueSubmit = vkQueueSubmit,
};
qfv_physdev_t physDev = {
	.p = {
		.properties = {
			.limits = {
				.nonCoherentAtomSize = 256,
			},
		},
	},
	.memory_properties = {
		.memoryTypeCount = 1,
		.memoryTypes = {
			{ .propertyFlags = 0xf, .heapIndex = 0 },
		},
		.memoryHeapCount = 1,
		.memoryHeaps = {
			{.size = 1024*1024, .flags = 1 },
		},
	},
};
qfv_device_t device = {
	.physDev = &physDev,
	.funcs = &dfuncs,
};

static void __attribute__ ((format (PRINTF, 2, 3), noreturn))
_error (int line, const char *fmt, ...)
{
	va_list     args;

	va_start (args, fmt);
	fprintf (stderr, "%d: ", line);
	vfprintf (stderr, fmt, args);
	fprintf (stderr, "\n");
	va_end (args);
	exit(1);
}
#define error(fmt...) _error(__LINE__, fmt)

int
main (int argc, char **argv)
{
	BT_Init (argv[0]);

	auto va_ctx = va_create_context (VA_CTX_COUNT);
	qfv_stagebuf_t *stage = QFV_CreateStagingBuffer (&device, "", 1024, 0,
													 va_ctx);

	if (stage->size != 1024) {
		error ("stage has incorrect size: %zd", stage->size);
	}
	if (!stage->data || stage->data != stage_memory) {
		error ("stage memory not mapped: d:%p, m:%p",
			   stage->data, stage_memory);
	}

	for (size_t i = 0; i < RB_buffer_size (&stage->packets); i++) {
		qfv_packet_t *p = &stage->packets.buffer[i];
		if (p->stage != stage) {
			error ("packet[%zd] stage not set: ps:%p s:%p", i,
				   p->stage, stage);
		}
		if (!p->cmd) {
			error ("packet[%zd] has no command buffer", i);
		}
		if (!p->fence) {
			error ("packet[%zd] has no fence", i);
		}
		if (vkGetFenceStatus (device.dev, p->fence) != VK_SUCCESS) {
			error ("packet[%zd].fence is not signaled", i);
		}
		if (p->offset || p->length) {
			error ("packet[%zd] size/length not initialized: o:%zd l:%zd",
				   i, p->offset, p->length);
		}
	}

	qfv_packet_t *packet = QFV_PacketAcquire (stage, "test");
	if (!packet) {
		error ("could not get a packet");
	}
	if (RB_DATA_AVAILABLE (stage->packets) != 1) {
		error ("in flight packet count incorrect");
	}
	if (vkGetFenceStatus (device.dev, packet->fence) != VK_NOT_READY) {
		error ("packet.fence is signaled");
	}
	if (QFV_PacketExtend (packet, 2048)) {
		error ("2048 byte request did not return null");
	}
	if (!QFV_PacketExtend (packet, 1024)) {
		error ("1024 byte request returned null");
	}
	if (QFV_PacketExtend (packet, 1)) {
		error ("1 byte request did not return null");
	}
	va_destroy_context (va_ctx);

	return 0;
}
