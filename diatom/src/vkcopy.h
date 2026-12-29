/* The frames of a Vulkan core that knows nothing of Diatom: any libretro core
 * hands over its own image each frame (set_image), as RetroArch takes it.
 * PPSSPP draws straight into images Diatom shows (src/vkhw.c); the others
 * would each want a patch as large as its, so theirs is drawn here, once,
 * into images made here and shared with the port the same way.
 *
 * Drawn, not copied: libretro promises that the image can be sampled, not
 * that it can be a copy's source, nor its format, and its view may turn the
 * channels round (libretro_vulkan.h, set_image). The whole view goes over the
 * frame's w x h, RetroArch's reading of the two.
 *
 * It costs the GPU one full frame more than PPSSPP's way, on every frame. On
 * the Mali-G31 a copy of the PSP's cost 1.5 ms at 1x and 4.1 ms at 2x
 * (2026-12-20); on the Adreno 650 it was not measured.
 *
 * Included once, by vkhw.c, whose calls and queue it uses. Every function on
 * the host's thread but vkcopy_take and vkcopy_done. */
#include "vkcopy_spv.h"

#define VKCOPY_CALLS(X) \
	X(vkCreateImageView) X(vkDestroyImageView) X(vkCreateSampler) X(vkDestroySampler) \
	X(vkCreateRenderPass) X(vkDestroyRenderPass) X(vkCreateFramebuffer) X(vkDestroyFramebuffer) \
	X(vkCreateShaderModule) X(vkDestroyShaderModule) X(vkCreatePipelineLayout) X(vkDestroyPipelineLayout) \
	X(vkCreateGraphicsPipelines) X(vkDestroyPipeline) X(vkCreateDescriptorSetLayout) \
	X(vkDestroyDescriptorSetLayout) X(vkCreateDescriptorPool) X(vkDestroyDescriptorPool) \
	X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets) X(vkCreateFence) X(vkDestroyFence) \
	X(vkWaitForFences) X(vkResetFences) X(vkCmdBeginRenderPass) X(vkCmdEndRenderPass) \
	X(vkCmdBindPipeline) X(vkCmdBindDescriptorSets) X(vkCmdSetViewport) X(vkCmdSetScissor) \
	X(vkCmdPushConstants) X(vkCmdDraw)
VKCOPY_CALLS(VK_DECLARE)

#define VKCOPY_FORMAT VK_FORMAT_R8G8B8A8_UNORM

static struct {
	bool on;                     /* the core's frames go this way */
	bool flip;                   /* the port reads the bottom row first */
	uint32_t w, h;               /* the images' size: grows, never shrinks */
	VkImage               img[DIATOM_GPU_SLOTS];
	VkDeviceMemory        mem[DIATOM_GPU_SLOTS];
	VkImageView           view[DIATOM_GPU_SLOTS];
	VkFramebuffer         fb[DIATOM_GPU_SLOTS];
	VkCommandBuffer       cb[DIATOM_GPU_SLOTS];
	VkDescriptorSet       set[DIATOM_GPU_SLOTS];
	VkFence               fence[DIATOM_GPU_SLOTS];   /* the slot's last frame is drawn */
	bool                  busy[DIATOM_GPU_SLOTS];    /* and was given to the GPU */
	VkSampler             sampler;
	VkRenderPass          pass;
	VkDescriptorSetLayout setl;
	VkPipelineLayout      layout;
	VkPipeline            pipe;
	VkDescriptorPool      dpool;
	VkCommandPool         cpool;
	/* What the core last handed over (vkcopy_take), under g_mx */
	bool                  have;
	VkImageView           src;
	VkImageLayout         src_layout;
	VkImage               src_image;
	VkImageSubresourceRange src_range;
	uint32_t              src_family;
	VkSemaphore           wait[8];
	uint32_t              nwait;
	VkSemaphore           signal;                    /* set_signal_semaphore's */
} g_copy;

/* set_image: kept for the frame's end (vkcopy_present). Any thread. */
static void vkcopy_take(const struct retro_vulkan_image *image, uint32_t nsem, const VkSemaphore *sems,
                        uint32_t family)
{
	pthread_mutex_lock(&g_mx);
	g_copy.have = image != NULL;
	if (image) {
		g_copy.src = image->image_view;
		g_copy.src_layout = image->image_layout;
		g_copy.src_image = image->create_info.image;
		g_copy.src_range = image->create_info.subresourceRange;
	}
	g_copy.src_family = family;
	g_copy.nwait = nsem < 8 ? nsem : 8;
	if (g_copy.nwait) memcpy(g_copy.wait, sems, sizeof sems[0] * g_copy.nwait);
	pthread_mutex_unlock(&g_mx);
}

/* The GPU is done with the frame drawn in `slot`, and so with the core's
 * things of that sync index: the port says when a frame it showed was read,
 * and nothing of one it dropped. Any thread. */
static void vkcopy_done(int slot)
{
	if (!g_copy.on || slot < 0 || !g_copy.busy[slot]) return;
	p_vkWaitForFences(g_ctx.device, 1, &g_copy.fence[slot], VK_TRUE, 1000000000ull);
}

static void vkcopy_free_images(void)
{
	VkDevice dev = g_ctx.device;
	int i;

	for (i = 0; i < DIATOM_GPU_SLOTS; i++) {
		if (g_copy.fb[i]) p_vkDestroyFramebuffer(dev, g_copy.fb[i], NULL);
		if (g_copy.view[i]) p_vkDestroyImageView(dev, g_copy.view[i], NULL);
		if (g_copy.img[i]) p_vkDestroyImage(dev, g_copy.img[i], NULL);
		if (g_copy.mem[i]) p_vkFreeMemory(dev, g_copy.mem[i], NULL);
		g_copy.fb[i] = VK_NULL_HANDLE;
		g_copy.view[i] = VK_NULL_HANDLE;
		g_copy.img[i] = VK_NULL_HANDLE;
		g_copy.mem[i] = VK_NULL_HANDLE;
	}
}

/* The slots' images at w x h, given to the port. Nothing of the old ones may
 * be on the GPU: the queue is drained first. */
static bool vkcopy_images(uint32_t w, uint32_t h, char *why, size_t n)
{
	VkDevice dev = g_ctx.device;
	diatom_gpu_images gi;
	int i;

	diatom_vk_idle();
	vkcopy_free_images();
	memset(&gi, 0, sizeof gi);
	gi.w = (int)w;
	gi.h = (int)h;
	gi.fourcc = DIATOM_VK_FOURCC_ABGR8888;
	for (i = 0; i < DIATOM_GPU_SLOTS; i++) {
		VkImageViewCreateInfo vci = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, NULL, 0, VK_NULL_HANDLE,
			VK_IMAGE_VIEW_TYPE_2D, VKCOPY_FORMAT, { 0 }, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
		VkFramebufferCreateInfo fci = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, NULL, 0, g_copy.pass,
			1, NULL, w, h, 1 };

		if (!vk_shared_image(g_iface.gpu, dev, w, h, &g_copy.img[i], &g_copy.mem[i], &gi.img[i], why, n))
			goto fail;
		gi.count++;
		vci.image = g_copy.img[i];
		if (p_vkCreateImageView(dev, &vci, NULL, &g_copy.view[i]) != VK_SUCCESS) {
			snprintf(why, n, "no view of the shared image");
			goto fail;
		}
		fci.pAttachments = &g_copy.view[i];
		if (p_vkCreateFramebuffer(dev, &fci, NULL, &g_copy.fb[i]) != VK_SUCCESS) {
			snprintf(why, n, "no framebuffer of the shared image");
			goto fail;
		}
	}
	/* The fds are the port's from here, taken or not */
	if (!diatom_port_gpu_images(&gi)) {
		snprintf(why, n, "the port did not take the images");
		vkcopy_free_images();
		return false;
	}
	g_copy.w = w;
	g_copy.h = h;
	return true;
fail:
	for (i = 0; i < gi.count; i++) close(gi.img[i].fd);
	vkcopy_free_images();
	return false;
}

static bool vkcopy_pipeline(char *why, size_t n)
{
	VkDevice dev = g_ctx.device;
	VkSamplerCreateInfo sci = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
		.magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR,
		.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
		.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
		.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE };
	/* Every pixel of the frame is written, and the port reads no other */
	VkAttachmentDescription att = { 0, VKCOPY_FORMAT, VK_SAMPLE_COUNT_1_BIT, VK_ATTACHMENT_LOAD_OP_DONT_CARE,
		VK_ATTACHMENT_STORE_OP_STORE, VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE,
		VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
	VkAttachmentReference ref = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
	VkSubpassDescription sub = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
		.colorAttachmentCount = 1, .pColorAttachments = &ref };
	VkRenderPassCreateInfo rci = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, NULL, 0, 1, &att, 1, &sub, 0, NULL };
	VkDescriptorSetLayoutBinding bind = { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
		VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
	VkDescriptorSetLayoutCreateInfo lci = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 1, &bind };
	VkPushConstantRange push = { VK_SHADER_STAGE_FRAGMENT_BIT, 0, 3 * sizeof(float) };
	VkPipelineLayoutCreateInfo pli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 1, &g_copy.setl,
		1, &push };
	VkDescriptorPoolSize psz = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, DIATOM_GPU_SLOTS };
	VkDescriptorPoolCreateInfo dpi = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL, 0, DIATOM_GPU_SLOTS,
		1, &psz };
	VkCommandPoolCreateInfo cpi = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL,
		VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, g_ctx.queue_family_index };
	VkShaderModuleCreateInfo vsi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof vkcopy_vert, vkcopy_vert };
	VkShaderModuleCreateInfo fsi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof vkcopy_frag, vkcopy_frag };
	VkShaderModule vs = VK_NULL_HANDLE, fs = VK_NULL_HANDLE;
	VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, VK_NULL_HANDLE,
		VK_COMMAND_BUFFER_LEVEL_PRIMARY, DIATOM_GPU_SLOTS };
	VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, NULL, 0 };
	bool ok = false;
	int i;

#define VKCOPY_TRY(call) do { if ((call) != VK_SUCCESS) { snprintf(why, n, "%.60s failed", #call); goto out; } } while (0)
	VKCOPY_TRY(p_vkCreateSampler(dev, &sci, NULL, &g_copy.sampler));
	VKCOPY_TRY(p_vkCreateRenderPass(dev, &rci, NULL, &g_copy.pass));
	VKCOPY_TRY(p_vkCreateDescriptorSetLayout(dev, &lci, NULL, &g_copy.setl));
	VKCOPY_TRY(p_vkCreatePipelineLayout(dev, &pli, NULL, &g_copy.layout));
	VKCOPY_TRY(p_vkCreateDescriptorPool(dev, &dpi, NULL, &g_copy.dpool));
	VKCOPY_TRY(p_vkCreateCommandPool(dev, &cpi, NULL, &g_copy.cpool));
	cai.commandPool = g_copy.cpool;
	VKCOPY_TRY(p_vkAllocateCommandBuffers(dev, &cai, g_copy.cb));
	for (i = 0; i < DIATOM_GPU_SLOTS; i++) {
		VkDescriptorSetAllocateInfo dai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, g_copy.dpool,
			1, &g_copy.setl };

		VKCOPY_TRY(p_vkAllocateDescriptorSets(dev, &dai, &g_copy.set[i]));
		VKCOPY_TRY(p_vkCreateFence(dev, &fci, NULL, &g_copy.fence[i]));
	}
	VKCOPY_TRY(p_vkCreateShaderModule(dev, &vsi, NULL, &vs));
	VKCOPY_TRY(p_vkCreateShaderModule(dev, &fsi, NULL, &fs));
	{
		VkPipelineShaderStageCreateInfo st[2] = {
			{ .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT,
			  .module = vs, .pName = "main" },
			{ .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
			  .module = fs, .pName = "main" } };
		VkPipelineVertexInputStateCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
		VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
			.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
		VkPipelineViewportStateCreateInfo vp = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
			.viewportCount = 1, .scissorCount = 1 };
		VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
			.polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .lineWidth = 1.0f };
		VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
			.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
		VkPipelineColorBlendAttachmentState ba = { .colorWriteMask = 0xf };
		VkPipelineColorBlendStateCreateInfo bs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
			.attachmentCount = 1, .pAttachments = &ba };
		VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
		VkPipelineDynamicStateCreateInfo ds = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
			.dynamicStateCount = 2, .pDynamicStates = dyn };
		VkGraphicsPipelineCreateInfo gci = { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
			.stageCount = 2, .pStages = st, .pVertexInputState = &vi, .pInputAssemblyState = &ia,
			.pViewportState = &vp, .pRasterizationState = &rs, .pMultisampleState = &ms,
			.pColorBlendState = &bs, .pDynamicState = &ds, .layout = g_copy.layout, .renderPass = g_copy.pass };

		VKCOPY_TRY(p_vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gci, NULL, &g_copy.pipe));
	}
	ok = true;
out:
	if (vs) p_vkDestroyShaderModule(dev, vs, NULL);
	if (fs) p_vkDestroyShaderModule(dev, fs, NULL);
	return ok;
}

/* The core shared no images as its context came up: its frames go this way,
 * in images of w x h to begin with */
static bool vkcopy_begin(int w, int h, bool flip, char *why, size_t n)
{
#define VKCOPY_LOAD(c) \
	p_##c = (PFN_##c)p_vkGetDeviceProcAddr(g_ctx.device, #c); \
	if (!p_##c) { snprintf(why, n, "the device has no %s", #c); return false; }
	VKCOPY_CALLS(VKCOPY_LOAD)
	g_copy.flip = flip;
	if (!vkcopy_pipeline(why, n)) return false;
	/* A core's largest frame may be far from what it draws: up to the panel's
	 * size at first, and more when a frame asks for it */
	if (w <= 0 || w > 1920) w = 1920;
	if (h <= 0 || h > 1440) h = 1440;
	if (!vkcopy_images((uint32_t)w, (uint32_t)h, why, n)) return false;
	g_copy.on = true;
	return true;
}

/* The core's frame, w x h, drawn into the slot's image and given to the port
 * (video_refresh with RETRO_HW_FRAME_BUFFER_VALID). An image handed over
 * once and shown twice is drawn twice, its semaphores waited on once. */
static void vkcopy_present(uint32_t w, uint32_t h)
{
	static const VkPipelineStageFlags at[8] = {
		VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
		VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
		VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
		VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT };
	VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL,
	                                VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };
	VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO };
	VkSemaphore wait[8], done[2];
	VkCommandBuffer cmds[sizeof g_cmds / sizeof g_cmds[0] + 1], cb;
	VkImageSubresourceRange all = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
	uint32_t ncmds, nwait, family = g_ctx.queue_family_index, src_family;
	VkImageSubresourceRange src_range;
	VkDescriptorImageInfo di;
	VkImage src_image;
	bool have;
	int slot, fd;
	float push[3];
	VkResult r;

	if (!w || !h || w > 4096 || h > 4096) return;
	if (w > g_copy.w || h > g_copy.h) {
		char why[160] = "";

		if (!vkcopy_images(w > g_copy.w ? w : g_copy.w, h > g_copy.h ? h : g_copy.h, why, sizeof why)) {
			logf_(DIATOM_LOG_ERROR, "vk: no images for a frame of %ux%u: %s", w, h, why);
			g_copy.on = false;
			return;
		}
	}
	slot = diatom_port_gpu_slot();
	if (slot < 0) return;
	vkcopy_done(slot);
	pthread_mutex_lock(&g_mx);
	have = g_copy.have;
	di.sampler = g_copy.sampler;
	di.imageView = g_copy.src;
	di.imageLayout = g_copy.src_layout;
	src_image = g_copy.src_image;
	src_range = g_copy.src_range;
	src_family = g_copy.src_family;
	nwait = g_copy.nwait;
	memcpy(wait, g_copy.wait, sizeof wait);
	g_copy.nwait = 0;
	g_copy.src_family = VK_QUEUE_FAMILY_IGNORED;
	ncmds = g_ncmds;
	memcpy(cmds, g_cmds, sizeof cmds[0] * ncmds);
	g_ncmds = 0;
	si.signalSemaphoreCount = 1;
	done[0] = g_sem[slot];
	if (g_copy.signal) done[si.signalSemaphoreCount++] = g_copy.signal;
	g_copy.signal = VK_NULL_HANDLE;
	pthread_mutex_unlock(&g_mx);
	if (!have) return;

	{
		VkWriteDescriptorSet wr = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_copy.set[slot],
			.descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &di };

		p_vkUpdateDescriptorSets(g_ctx.device, 1, &wr, 0, NULL);
	}
	cb = g_copy.cb[slot];
	p_vkBeginCommandBuffer(cb, &bi);
	/* The core drew it on another queue family and let go of it there */
	if (src_family != VK_QUEUE_FAMILY_IGNORED && src_family != family) {
		VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, 0, VK_ACCESS_SHADER_READ_BIT,
			di.imageLayout, di.imageLayout, src_family, family, src_image, src_range };

		p_vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0,
		                       0, NULL, 0, NULL, 1, &b);
	}
	{
		/* With no semaphore the core's own barrier need not reach past what
		 * it submitted: its writes are made visible to the read here */
		VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_MEMORY_WRITE_BIT,
			VK_ACCESS_SHADER_READ_BIT };
		VkRenderPassBeginInfo rb = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, NULL, g_copy.pass, g_copy.fb[slot],
			{ { 0, 0 }, { w, h } }, 0, NULL };
		VkViewport vp = { 0, 0, (float)w, (float)h, 0, 1 };
		VkRect2D sc = { { 0, 0 }, { w, h } };
		/* Let go to GL, as PPSSPP's images are (VK_QUEUE_FAMILY_FOREIGN_EXT) */
		VkImageMemoryBarrier to_gl = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL,
			VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
			VK_IMAGE_LAYOUT_GENERAL, family, VK_QUEUE_FAMILY_FOREIGN_EXT, g_copy.img[slot], all };

		push[0] = 1.0f / (float)w;
		push[1] = 1.0f / (float)h;
		push[2] = g_copy.flip ? 1.0f : 0.0f;
		p_vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0,
		                       1, &mb, 0, NULL, 0, NULL);
		p_vkCmdBeginRenderPass(cb, &rb, VK_SUBPASS_CONTENTS_INLINE);
		p_vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, g_copy.pipe);
		p_vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, g_copy.layout, 0, 1, &g_copy.set[slot], 0, NULL);
		p_vkCmdPushConstants(cb, g_copy.layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof push, push);
		p_vkCmdSetViewport(cb, 0, 1, &vp);
		p_vkCmdSetScissor(cb, 0, 1, &sc);
		p_vkCmdDraw(cb, 3, 1, 0, 0);
		p_vkCmdEndRenderPass(cb);
		p_vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
		                       0, 0, NULL, 0, NULL, 1, &to_gl);
	}
	p_vkEndCommandBuffer(cb);
	cmds[ncmds++] = cb;
	si.waitSemaphoreCount = nwait;
	si.pWaitSemaphores = wait;
	si.pWaitDstStageMask = at;
	si.commandBufferCount = ncmds;
	si.pCommandBuffers = cmds;
	si.pSignalSemaphores = done;
	p_vkResetFences(g_ctx.device, 1, &g_copy.fence[slot]);
	pthread_mutex_lock(&g_queue_mx);
	r = p_vkQueueSubmit(g_ctx.queue, 1, &si, g_copy.fence[slot]);
	pthread_mutex_unlock(&g_queue_mx);
	g_copy.busy[slot] = r == VK_SUCCESS;
	if (r != VK_SUCCESS) {
		static bool told;

		if (!told) logf_(DIATOM_LOG_ERROR, "vk: a frame was not submitted (%d)", r);
		told = true;
		return;
	}
	fd = vk_sync_fd(g_ctx.device, g_sem[slot]);
	diatom_port_gpu_drawn(slot, fd);
}

/* With the queue idle, before the device goes */
static void vkcopy_end(void)
{
	VkDevice dev = g_ctx.device;
	int i;

	if (dev && p_vkCreateSampler) {
		vkcopy_free_images();
		for (i = 0; i < DIATOM_GPU_SLOTS; i++)
			if (g_copy.fence[i]) p_vkDestroyFence(dev, g_copy.fence[i], NULL);
		if (g_copy.pipe) p_vkDestroyPipeline(dev, g_copy.pipe, NULL);
		if (g_copy.layout) p_vkDestroyPipelineLayout(dev, g_copy.layout, NULL);
		if (g_copy.setl) p_vkDestroyDescriptorSetLayout(dev, g_copy.setl, NULL);
		if (g_copy.dpool) p_vkDestroyDescriptorPool(dev, g_copy.dpool, NULL);
		if (g_copy.cpool) p_vkDestroyCommandPool(dev, g_copy.cpool, NULL);
		if (g_copy.pass) p_vkDestroyRenderPass(dev, g_copy.pass, NULL);
		if (g_copy.sampler) p_vkDestroySampler(dev, g_copy.sampler, NULL);
	}
	memset(&g_copy, 0, sizeof g_copy);
	p_vkCreateSampler = NULL;
}
