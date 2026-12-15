// Included inside namespace gt2view by vk_scene_renderer.cpp.
void VkSceneRenderer::DestroyWarp() {
    if (warpPipeline_) vkDestroyPipeline(device_,warpPipeline_,nullptr);
    if (warpLayout_) vkDestroyPipelineLayout(device_,warpLayout_,nullptr);
    if (warpPool_) vkDestroyDescriptorPool(device_,warpPool_,nullptr);
    if (warpSetLayout_) vkDestroyDescriptorSetLayout(device_,warpSetLayout_,nullptr);
    if (warpSampler_) vkDestroySampler(device_,warpSampler_,nullptr);
    DestroyBuffer(warpBuffer_);
    DestroyImage(warpDepth_);
    warpPipeline_={}; warpLayout_={}; warpPool_={}; warpSetLayout_={}; warpSampler_={};
    warpTarget_={}; warpFailed_=false;
}

bool VkSceneRenderer::EnableWarp(bool on) {
    if (!on) {
        if (warpPipeline_) { WaitFrame(); DestroyWarp(); }
        return false;
    }
    if (warpPipeline_) return true;
    if (!useDynamicRendering_ || warpFailed_ || !stereoReady_) return false;
    VkImageFormatProperties props{};
    if(vkGetPhysicalDeviceImageFormatProperties(physical_,kDepthFormat,VK_IMAGE_TYPE_2D,VK_IMAGE_TILING_OPTIMAL,
         VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,0,&props)!=VK_SUCCESS ||
         !(props.sampleCounts & stereoSamples_) || props.maxArrayLayers<2) {
        warpFailed_=true;
        std::printf("AppSW: sampled stereo depth unavailable at this MSAA level\n");
        return false;
    }
    static const uint32_t vs[] =
#include "warp.vert.inc"
    ;
    static const uint32_t fs[] =
#include "warp.frag.inc"
    ;
    static const uint32_t ms[] =
#include "warp_ms.frag.inc"
    ;
    VkShaderModule shaders[2]{};
    try {
        warpDepth_=CreateImage(stereoExtent_,kDepthFormat,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,
                               stereoSamples_,VK_IMAGE_ASPECT_DEPTH_BIT,2);
        warpBuffer_=CreateBuffer(sizeof(warp::Uniform),VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        si.addressModeU=si.addressModeV=si.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        Check(vkCreateSampler(device_,&si,nullptr,&warpSampler_),"warp sampler");
        VkDescriptorSetLayoutBinding bindings[2]={{0,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr},
                                                  {1,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr}};
        VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        dl.bindingCount=2; dl.pBindings=bindings;
        Check(vkCreateDescriptorSetLayout(device_,&dl,nullptr,&warpSetLayout_),"warp set layout");
        VkDescriptorPoolSize sizes[2]={{bindings[0].descriptorType,1},{bindings[1].descriptorType,1}};
        VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pool.poolSizeCount=2; pool.pPoolSizes=sizes; pool.maxSets=1;
        Check(vkCreateDescriptorPool(device_,&pool,nullptr,&warpPool_),"warp pool");
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool=warpPool_; ai.descriptorSetCount=1; ai.pSetLayouts=&warpSetLayout_;
        Check(vkAllocateDescriptorSets(device_,&ai,&warpSet_),"warp set");
        VkDescriptorImageInfo image{warpSampler_,warpDepth_.view,VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
        VkDescriptorBufferInfo data{warpBuffer_.buffer,0,sizeof(warp::Uniform)};
        VkWriteDescriptorSet writes[2]{};
        for(uint32_t i=0;i<2;++i) {
            writes[i].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[i].dstSet=warpSet_; writes[i].dstBinding=i; writes[i].descriptorCount=1;
            writes[i].descriptorType=bindings[i].descriptorType;
        }
        writes[0].pImageInfo=&image; writes[1].pBufferInfo=&data;
        vkUpdateDescriptorSets(device_,2,writes,0,nullptr);
        VkPushConstantRange range{VK_SHADER_STAGE_FRAGMENT_BIT,0,4};
        VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layout.setLayoutCount=1; layout.pSetLayouts=&warpSetLayout_; layout.pushConstantRangeCount=1; layout.pPushConstantRanges=&range;
        Check(vkCreatePipelineLayout(device_,&layout,nullptr,&warpLayout_),"warp layout");
        VkPipelineShaderStageCreateInfo stages[2]{};
        for(int i=0;i<2;++i) {
            VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            const bool multi=stereoSamples_!=VK_SAMPLE_COUNT_1_BIT;
            sm.pCode=i==0?vs:multi?ms:fs; sm.codeSize=i==0?sizeof(vs):multi?sizeof(ms):sizeof(fs);
            Check(vkCreateShaderModule(device_,&sm,nullptr,&shaders[i]),"warp shader");
            stages[i].sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            stages[i].stage=i==0?VK_SHADER_STAGE_VERTEX_BIT:VK_SHADER_STAGE_FRAGMENT_BIT;
            stages[i].module=shaders[i]; stages[i].pName="main";
        }
        VkPipelineVertexInputStateCreateInfo vertex{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        assembly.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        raster.lineWidth=1;
        VkPipelineMultisampleStateCreateInfo samples{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        samples.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        depth.depthTestEnable=depth.depthWriteEnable=VK_TRUE; depth.depthCompareOp=VK_COMPARE_OP_ALWAYS;
        VkPipelineColorBlendAttachmentState attachment{}; attachment.colorWriteMask=15;
        VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        blend.attachmentCount=1; blend.pAttachments=&attachment;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount=vp.scissorCount=1;
        VkDynamicState states[]={VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dyn.dynamicStateCount=2; dyn.pDynamicStates=states;
        VkFormat format=VK_FORMAT_R16G16B16A16_SFLOAT;
        VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        rendering.colorAttachmentCount=1; rendering.pColorAttachmentFormats=&format; rendering.depthAttachmentFormat=kDepthFormat;
        VkGraphicsPipelineCreateInfo pi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        pi.pNext=&rendering; pi.layout=warpLayout_; pi.stageCount=2; pi.pStages=stages;
        pi.pVertexInputState=&vertex; pi.pInputAssemblyState=&assembly; pi.pRasterizationState=&raster;
        pi.pViewportState=&vp; pi.pMultisampleState=&samples; pi.pDepthStencilState=&depth;
        pi.pColorBlendState=&blend; pi.pDynamicState=&dyn;
        Check(vkCreateGraphicsPipelines(device_,VK_NULL_HANDLE,1,&pi,nullptr,&warpPipeline_),"warp pipeline");
    } catch(const std::exception& e) {
        std::printf("AppSW unavailable: %s\n",e.what());
        DestroyWarp(); warpFailed_=true;
    }
    for(auto shader:shaders) if(shader) vkDestroyShaderModule(device_,shader,nullptr);
    return warpPipeline_!=VK_NULL_HANDLE;
}

void VkSceneRenderer::RecordWarp() {
    std::memcpy(warpBuffer_.mapped,&warpData_,sizeof(warpData_));
    Transition(cmd_,warpDepth_.image,VK_IMAGE_ASPECT_DEPTH_BIT,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
        VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT,
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,2);
    const auto& t=warpTarget_;
    Transition(cmd_,t.image[0],VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        0,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,2);
    Transition(cmd_,t.image[1],VK_IMAGE_ASPECT_DEPTH_BIT,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
        0,VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,2);
    for(int eye=0;eye<2;++eye) {
        VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        color.imageView=t.view[0][eye]; color.imageLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color.loadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE; color.storeOp=VK_ATTACHMENT_STORE_OP_STORE;
        auto depth=color; depth.imageView=t.view[1][eye]; depth.imageLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        VkRenderingInfo r{VK_STRUCTURE_TYPE_RENDERING_INFO};
        r.renderArea.extent=t.extent; r.layerCount=1; r.colorAttachmentCount=1; r.pColorAttachments=&color; r.pDepthAttachment=&depth;
        cmdBeginRendering_(cmd_,&r);
        VkViewport viewport{0,0,float(t.extent.width),float(t.extent.height),0,1};
        vkCmdSetViewport(cmd_,0,1,&viewport); vkCmdSetScissor(cmd_,0,1,&r.renderArea);
        vkCmdBindPipeline(cmd_,VK_PIPELINE_BIND_POINT_GRAPHICS,warpPipeline_);
        vkCmdBindDescriptorSets(cmd_,VK_PIPELINE_BIND_POINT_GRAPHICS,warpLayout_,0,1,&warpSet_,0,nullptr);
        vkCmdPushConstants(cmd_,warpLayout_,VK_SHADER_STAGE_FRAGMENT_BIT,0,4,&eye);
        vkCmdDraw(cmd_,3,1,0,0);
        cmdEndRendering_(cmd_);
    }
    warpTarget_={};
}
