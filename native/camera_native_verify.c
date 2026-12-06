/* Owned inert fixtures. Recovered game functions are never embedded or executed. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "camera_native.c"

#define REQUIRE(test) do {if(!(test)) {fprintf(stderr,"Check failed line %d: %s\n",__LINE__,#test);return 1;}} while(0)
static unsigned cases,step_calls,follow_calls,call_order,normal_routes,inner_routes;
static BOOL route_enabled;
static void (*original_effect)(void *);
static void *last_self,*last_camera;static float last_body[3];
static const size_t owned_size=0x600000;
static const uint32_t actor_at=0x530000,controller_at=0x540000,camera_at=0x550000,scene_at=0x560000,ui_at=0x520000;
static unsigned char *owned_image,*baseline;
static HWND owned_window=(HWND)(uintptr_t)0x123456;
static unsigned entry_logs,reason_logs,allow_logs;
static void pass(const char *name) {printf("CASE %s PASS\n",name);cases++;}
static void silent(const char *format,...) {(void)format;}
static void counting_log(const char *format,...) {
    if(strstr(format,"body hook reached")) entry_logs++;
    if(strstr(format,"body policy=")) reason_logs++;
    if(strstr(format,"body first update")) allow_logs++;
}
static void original_mock(void *self) {
    step_calls++;last_self=self;call_order=call_order*10+2;
    if(original_effect) original_effect(self);
    if(route_enabled) {
        if(!owned_image[actor_at+0x12fe]) {normal_routes++;return;}
        inner_routes++;
    }
}
static HWND WINAPI foreground_mock(void) {return owned_window;}
static void effect_yaw(void *self) {(void)self;float value=23;memcpy(owned_image+camera_at+0xb4,&value,4);}
static void effect_body(void *self) {(void)self;float value[]={-0.75f,0,0.5f};memcpy(owned_image+actor_at+0xa08,value,12);}
static void effect_no_player(void *self) {(void)self;memset(owned_image+reviewed.player_rva,0,8);}
static void effect_pause(void *self) {(void)self;owned_image[ui_at+0xac]=1;}
static void effect_recover_pause(void *self) {(void)self;owned_image[ui_at+0xac]=0;}
static void effect_scene(void *self) {
    (void)self;uintptr_t scene=(uintptr_t)owned_image+0x580000,camera=(uintptr_t)owned_image+0x590000;
    memcpy(owned_image+controller_at+0x898,&scene,8);memcpy(owned_image+ui_at+0x60,&scene,8);
    memcpy(owned_image+ui_at+0x48,&camera,8);memcpy((void*)(scene+0x1f8),&camera,8);
    memcpy((void*)(camera+0x128),&scene,8);memcpy((void*)(camera+0xb0),baseline+camera_at+0xb0,8);
    memcpy((void*)(camera+0xf8),baseline+camera_at+0xf8,12);*(unsigned char*)(camera+0x223)=0;
}
static void effect_actor_exit(void *self) {(void)self;DWORD value=0x100;memcpy(owned_image+actor_at+0xdf8,&value,4);}
static void effect_null_yaw_priority(void *self) {(void)self;float value=-0.0f;memcpy(owned_image+camera_at+0xb0,&value,4);}
static void follow_mock(const float *body,void *camera) {
    /* Owned effect contract, not an emulation or execution of the game setter. */
    follow_calls++;last_camera=camera;memcpy(last_body,body,sizeof(last_body));call_order=call_order*10+1;
    float before=7.0f,target=body[0]*11.0f+body[2]*3.0f;
    memcpy((unsigned char*)camera+0xb0,&before,4);memcpy((unsigned char*)camera+0xb4,&target,4);
}
static void write_ptr(unsigned char *image,uint32_t rva,uintptr_t value) {memcpy(image+rva,&value,sizeof(value));}
static void write_body(float x,float y,float z) {float body[]={x,y,z};memcpy(owned_image+actor_at+0xa08,body,sizeof(body));}
static void reset_owned(void) {
    memcpy(owned_image,baseline,owned_size);original_step=original_mock;native_follow=follow_mock;
    step_calls=follow_calls=call_order=normal_routes=inner_routes=0;original_effect=NULL;route_enabled=FALSE;
    native_foreground=GetForegroundWindow;last_self=last_camera=NULL;memset(last_body,0,sizeof(last_body));
    zh_camera_native_set(TRUE);
}
static int unchanged_game(void) {REQUIRE(!memcmp(owned_image,baseline,owned_size));return 0;}
static int expect_step(void *self,uintptr_t caller,HWND foreground,BOOL allow) {
    unsigned original_count=step_calls,follow_count=follow_calls;unsigned char *before=malloc(owned_size);REQUIRE(before);
    memcpy(before,owned_image,owned_size);call_order=0;
    step_with_camera(self,caller,foreground,FALSE);
    REQUIRE(step_calls==original_count+1 && last_self==self);
    REQUIRE(follow_calls==follow_count+(allow?1:0) && call_order==(allow?21u:2u));
    if(allow) {
        REQUIRE(last_camera==owned_image+camera_at);
        REQUIRE(!memcmp(last_body,before+actor_at+0xa08,sizeof(last_body)));
        /* Ignore only the two approved camera yaw floats; everything else,
         * including body, input bits, IAT, cursor, controls and dirty223, matches. */
        memcpy(before+camera_at+0xb0,owned_image+camera_at+0xb0,8);
    }
    REQUIRE(!memcmp(before,owned_image,owned_size));free(before);return 0;
}
static int verify_owned(void) {
    owned_image=VirtualAlloc(NULL,owned_size,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE);REQUIRE(owned_image);
    memset(owned_image,0xa7,owned_size);NativeModel model=reviewed;char owned_sha[2][65];
    for(unsigned i=0;i<2;i++) memset(owned_image+model.functions[i].rva,0x90+i,model.functions[i].size);
    memcpy(owned_image+model.functions[0].rva,model.prefix,sizeof(model.prefix));
    for(unsigned i=0;i<2;i++) {
        REQUIRE(sha256_hex(owned_image+model.functions[i].rva,model.functions[i].size,owned_sha[i]));
        model.functions[i].sha256=owned_sha[i];
    }
    write_ptr(owned_image,model.viewport_rva,(uintptr_t)owned_image+0x510000);
    write_ptr(owned_image,model.keyboard_rva,(uintptr_t)owned_image+0x510000);
    write_ptr(owned_image,model.mouse_rva,(uintptr_t)owned_image+0x510000);
    write_ptr(owned_image,model.callback_rva,(uintptr_t)owned_image+model.input_rva);
    write_ptr(owned_image,model.ui_rva,(uintptr_t)owned_image+ui_at);
    write_ptr(owned_image,model.player_rva,(uintptr_t)owned_image+actor_at);
    write_ptr(owned_image,model.hwnd_rva,(uintptr_t)owned_window);
    write_ptr(owned_image,actor_at+0xd40,(uintptr_t)owned_image+controller_at);
    write_ptr(owned_image,controller_at,(uintptr_t)owned_image+model.vmt_rva);
    write_ptr(owned_image,model.vmt_rva+0xf0,(uintptr_t)owned_image+model.functions[0].rva);
    write_ptr(owned_image,controller_at+0x28,(uintptr_t)owned_image+actor_at);
    write_ptr(owned_image,controller_at+0x898,(uintptr_t)owned_image+scene_at);
    write_ptr(owned_image,ui_at+0x60,(uintptr_t)owned_image+scene_at);
    write_ptr(owned_image,ui_at+0x48,(uintptr_t)owned_image+camera_at);
    write_ptr(owned_image,scene_at+0x1f8,(uintptr_t)owned_image+camera_at);
    write_ptr(owned_image,camera_at+0x128,(uintptr_t)owned_image+scene_at);
    DWORD flags=0;memcpy(owned_image+actor_at+0xdf4,&flags,4);flags=2;memcpy(owned_image+actor_at+0xdf8,&flags,4);
    owned_image[actor_at+0x12fe]=0;
    owned_image[ui_at+0xac]=owned_image[ui_at+0xaf]=owned_image[ui_at+0xb0]=0;
    owned_image[controller_at+0x58]=owned_image[controller_at+0x96e]=owned_image[camera_at+0x223]=0;
    owned_image[model.native_follow_rva]=owned_image[model.manual_rva]=owned_image[model.cursor_mode_rva]=owned_image[model.controller_mode_rva]=0;
    float forward[]={0,0,-1},yaw[]={0,0};
    memcpy(owned_image+camera_at+0xf8,forward,sizeof(forward));memcpy(owned_image+camera_at+0xb0,yaw,sizeof(yaw));
    write_body(0.5f,0.0f,0.75f);
    float aim[]={-99.0f,5.0f,-77.0f};memcpy(owned_image+actor_at+0xcf0,aim,sizeof(aim));
    baseline=malloc(owned_size);REQUIRE(baseline);memcpy(baseline,owned_image,owned_size);
    ZhCameraHookSpec spec,unchanged;memset(&unchanged,0x5a,sizeof(unchanged));spec=unchanged;
    REQUIRE(!zh_camera_native_prepare(owned_image,"unknown",silent,&spec));
    REQUIRE(!memcmp(&spec,&unchanged,sizeof(spec)));REQUIRE(!unchanged_game());
    pass("unknown_exe_hash_preserves_output_and_game_bytes");
    REQUIRE(!zh_camera_native_prepare(owned_image,reviewed.exe_sha256,silent,&spec));
    REQUIRE(!memcmp(&spec,&unchanged,sizeof(spec)));REQUIRE(!unchanged_game());
    pass("production_contract_refuses_owned_inert_bodies");
    REQUIRE(!prepare_model(NULL,model.exe_sha256,silent,&spec,&model));
    REQUIRE(!prepare_model(owned_image,NULL,silent,&spec,&model));
    REQUIRE(!prepare_model(owned_image,model.exe_sha256,silent,NULL,&model));
    REQUIRE(!prepare_model(owned_image,model.exe_sha256,silent,&spec,NULL));
    REQUIRE(!prepare_model((unsigned char*)(UINTPTR_MAX-3),model.exe_sha256,silent,&spec,&model));
    REQUIRE(!memcmp(&spec,&unchanged,sizeof(spec)));pass("invalid_arguments_and_address_overflow_refused");
    REQUIRE(prepare_model(owned_image,model.exe_sha256,silent,&spec,&model));
    REQUIRE(spec.rva==model.functions[0].rva && spec.size==17 && spec.replacement==step_hook &&
            spec.original==(void**)&original_step && original_step==NULL &&
            native_follow==(NativeFollow)(owned_image+model.functions[1].rva));
    REQUIRE(!memcmp(spec.signature,model.prefix,17));REQUIRE(!unchanged_game());
    pass("preparation_returns_only_code_detour_and_preserves_entire_image_including_iat");
    for(unsigned i=0;i<2;i++) {
        const NativeFunction *fn=&model.functions[i];const unsigned offsets[]={0,fn->size/2,fn->size-1};
        for(unsigned j=0;j<3;j++) {
            owned_image[fn->rva+offsets[j]]^=1;spec=unchanged;
            REQUIRE(!prepare_model(owned_image,model.exe_sha256,silent,&spec,&model));
            REQUIRE(!memcmp(&spec,&unchanged,sizeof(spec)));owned_image[fn->rva+offsets[j]]^=1;
        }
    }
    REQUIRE(!unchanged_game());pass("update_and_yaw_setter_complete_head_middle_tail_mutations_refused");
    write_ptr(owned_image,model.vmt_rva+0xf0,(uintptr_t)owned_image+model.functions[1].rva);spec=unchanged;
    REQUIRE(!prepare_model(owned_image,model.exe_sha256,silent,&spec,&model));
    REQUIRE(!memcmp(&spec,&unchanged,sizeof(spec)));memcpy(owned_image,baseline,owned_size);
    pass("wrong_actual_vmt_f0_slot_refused");
    DWORD old;
    for(unsigned i=0;i<2;i++) {
        void *page=(void*)((uintptr_t)(owned_image+model.functions[i].rva)&~(uintptr_t)4095);
        REQUIRE(VirtualProtect(page,8192,PAGE_READWRITE,&old));spec=unchanged;
        REQUIRE(!prepare_model(owned_image,model.exe_sha256,silent,&spec,&model));
        REQUIRE(!memcmp(&spec,&unchanged,sizeof(spec)));REQUIRE(VirtualProtect(page,8192,old,&old));
    }
    pass("nonexecutable_update_or_yaw_setter_refused");
    void *page=(void*)((uintptr_t)(owned_image+model.player_rva)&~(uintptr_t)4095);
    REQUIRE(VirtualProtect(page,4096,PAGE_NOACCESS,&old));spec=unchanged;
    REQUIRE(!prepare_model(owned_image,model.exe_sha256,silent,&spec,&model));
    REQUIRE(!memcmp(&spec,&unchanged,sizeof(spec)));REQUIRE(VirtualProtect(page,4096,old,&old));
    pass("unreadable_static_owner_slot_refused");
    REQUIRE(prepare_model(owned_image,model.exe_sha256,silent,&spec,&model));
    const uintptr_t caller=(uintptr_t)owned_image+0xaa998;void *self=owned_image+controller_at;
    reset_owned();zh_camera_native_set(FALSE);REQUIRE(native_enabled==FALSE);
    zh_camera_native_set(TRUE);REQUIRE(native_enabled==TRUE);REQUIRE(!unchanged_game());
    pass("set_changes_only_plugin_policy_no_input_or_native_flag_writes");
    reset_owned();REQUIRE(!expect_step(self,caller,owned_window,TRUE));
    pass("valid_body_follow_updates_only_camera_yaw_after_original_once");
    reset_owned();zh_camera_native_set(FALSE);REQUIRE(!expect_step(self,caller,owned_window,FALSE));
    pass("disabled_keeps_original_and_entire_game_image_unchanged");
    reset_owned();REQUIRE(!expect_step(self,caller+1,owned_window,TRUE));
    pass("whole_update_does_not_depend_on_optional_inner_callsite_return_address");
    reset_owned();unsigned before=step_calls;step_hook((unsigned char*)self+8);
    REQUIRE(step_calls==before+1 && follow_calls==0 && last_self==(unsigned char*)self+8);REQUIRE(!unchanged_game());
    pass("actual_wrapper_for_other_controller_forwards_once");
    reset_owned();write_body(-1,0,0);REQUIRE(!expect_step(self,caller,owned_window,TRUE));
    REQUIRE(last_body[0]==-1 && last_body[2]==0);
    write_body(1,0,0);REQUIRE(!expect_step(self,caller,owned_window,TRUE));
    REQUIRE(last_body[0]==1 && last_body[2]==0);float target;
    memcpy(&target,owned_image+camera_at+0xb4,4);REQUIRE(target==11);
    pass("ad_body_rotation_uses_fresh_body_direction_each_frame_not_cursor_aim");
    reset_owned();owned_image[controller_at+0x96e]=1;
    REQUIRE(!expect_step(self,caller,owned_window,TRUE));
    pass("interaction_or_combat_gate_does_not_disable_custom_body_follow");
    reset_owned();owned_image[model.native_follow_rva]=1;
    REQUIRE(!expect_step(self,caller,owned_window,TRUE));
    pass("native_option_alone_does_not_claim_the_original_camera_branch_ran");
    reset_owned();owned_image[model.native_follow_rva]=owned_image[controller_at+0x96e]=1;
    REQUIRE(!expect_step(self,caller,owned_window,TRUE));
    pass("native_camfollow_blocked_by_interaction_still_gets_custom_body_follow");
    const uint32_t manual_slots[]={model.manual_rva,model.controller_mode_rva,camera_at+0x223};
    for(unsigned i=0;i<3;i++) {
        reset_owned();owned_image[manual_slots[i]]=1;
        REQUIRE(!expect_step(self,caller,owned_window,FALSE));
        REQUIRE(owned_image[manual_slots[i]]==1);
    }
    pass("manual_v_orbit_controller_and_cursor_compensation_have_priority_without_flag_clearing");
    reset_owned();owned_image[model.cursor_mode_rva]=1;
    REQUIRE(!expect_step(self,caller,owned_window,TRUE));
    owned_image[model.native_follow_rva]=1;REQUIRE(!expect_step(self,caller,owned_window,TRUE));
    pass("stale_cursor_submode_does_not_block_follow_or_incorrectly_deduplicate_native");
    reset_owned();owned_image[model.cursor_mode_rva]=1;
    write_ptr(owned_image,model.keyboard_rva,0);REQUIRE(!expect_step(self,caller,owned_window,FALSE));
    write_ptr(owned_image,model.keyboard_rva,(uintptr_t)owned_image+0x510000);
    REQUIRE(!expect_step(self,caller,NULL,FALSE));REQUIRE(!expect_step(self,caller,owned_window,TRUE));
    REQUIRE(owned_image[model.cursor_mode_rva]==1);pass("menu_and_focus_return_resume_with_stale_cursor_latch_untouched");
    reset_owned();write_ptr(owned_image,model.callback_rva,0);
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));pass("inactive_gameplay_callback_skips_camera");
    reset_owned();write_ptr(owned_image,model.viewport_rva,0);
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));pass("no_viewport_skips_camera");
    reset_owned();write_ptr(owned_image,model.keyboard_rva,(uintptr_t)owned_image+0x510100);
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));pass("settings_or_typing_keyboard_target_skips_camera");
    reset_owned();write_ptr(owned_image,model.ui_rva,0);
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));pass("missing_camera_ui_skips_camera");
    reset_owned();write_ptr(owned_image,model.ui_rva,UINTPTR_MAX-4);
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));pass("invalid_camera_ui_pointer_skips_safely");
    const uint32_t pause_flags[]={ui_at+0xac,ui_at+0xaf,ui_at+0xb0};
    for(unsigned i=0;i<3;i++) {reset_owned();owned_image[pause_flags[i]]=1;REQUIRE(!expect_step(self,caller,owned_window,FALSE));}
    pass("paused_suspended_or_preview_camera_ui_skips");
    reset_owned();write_ptr(owned_image,model.player_rva,0);
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));pass("no_player_skips_camera");
    reset_owned();write_ptr(owned_image,model.player_rva,1);
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));pass("invalid_player_pointer_skips_safely");
    reset_owned();write_ptr(owned_image,actor_at+0xd40,0);
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));pass("missing_player_controller_skips_camera");
    reset_owned();REQUIRE(!expect_step(owned_image+controller_at+8,caller,owned_window,FALSE));
    pass("other_actor_controller_cannot_move_active_camera");
    reset_owned();write_ptr(owned_image,controller_at+0x28,(uintptr_t)owned_image+actor_at+8);
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));pass("controller_actor_backlink_mismatch_skips");
    reset_owned();owned_image[controller_at+0x58]=1;
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));pass("disabled_controller_skips_camera");
    reset_owned();write_ptr(owned_image,controller_at+0x898,0);
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));pass("missing_scene_skips_camera");
    reset_owned();write_ptr(owned_image,ui_at+0x60,(uintptr_t)owned_image+scene_at+8);
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));pass("controller_scene_ui_owner_mismatch_skips");
    reset_owned();write_ptr(owned_image,ui_at+0x48,0);
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));pass("missing_active_camera_skips");
    reset_owned();write_ptr(owned_image,scene_at+0x1f8,(uintptr_t)owned_image+camera_at+8);
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));pass("scene_camera_is_not_active_render_camera_skips");
    reset_owned();write_ptr(owned_image,scene_at+0x1f8,UINTPTR_MAX-4);write_ptr(owned_image,ui_at+0x48,UINTPTR_MAX-4);
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));pass("invalid_camera_pointer_skips_without_dereference");
    reset_owned();write_ptr(owned_image,camera_at+0x128,(uintptr_t)owned_image+scene_at+8);
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));pass("camera_scene_backlink_mismatch_skips");
    reset_owned();page=(void*)((uintptr_t)(owned_image+camera_at)&~(uintptr_t)4095);
    REQUIRE(VirtualProtect(page,4096,PAGE_READONLY,&old));
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));REQUIRE(VirtualProtect(page,4096,old,&old));
    pass("readonly_camera_yaw_refuses_mutation_but_original_runs");
    reset_owned();write_body(0,0,0);REQUIRE(!expect_step(self,caller,owned_window,FALSE));
    write_body(NAN,0,1);REQUIRE(!expect_step(self,caller,owned_window,FALSE));
    write_body(1,INFINITY,0);REQUIRE(!expect_step(self,caller,owned_window,FALSE));
    write_body(0,1,0);REQUIRE(!expect_step(self,caller,owned_window,FALSE));
    write_body(3.4e38f,0,3.4e38f);REQUIRE(!expect_step(self,caller,owned_window,FALSE));
    pass("zero_nan_or_infinite_body_direction_skips_camera");
    reset_owned();float bad_forward[]={0,1,0};memcpy(owned_image+camera_at+0xf8,bad_forward,sizeof(bad_forward));
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));
    bad_forward[0]=NAN;memcpy(owned_image+camera_at+0xf8,bad_forward,sizeof(bad_forward));
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));pass("degenerate_or_nan_camera_forward_skips_native_angle_getter");
    reset_owned();float bad_yaw=NAN;memcpy(owned_image+camera_at+0xb4,&bad_yaw,4);
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));pass("nonfinite_camera_yaw_skips_native_setter");
    reset_owned();write_ptr(owned_image,model.hwnd_rva,0);
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));pass("missing_main_window_skips_camera");
    reset_owned();REQUIRE(!expect_step(self,caller,NULL,FALSE));
    REQUIRE(!expect_step(self,caller,(HWND)(uintptr_t)0x654321,FALSE));pass("focus_loss_and_other_foreground_window_skip_camera");
    reset_owned();write_ptr(owned_image,model.mouse_rva,0);
    REQUIRE(!expect_step(self,caller,owned_window,TRUE));
    write_ptr(owned_image,model.mouse_rva,(uintptr_t)owned_image+0x510100);
    REQUIRE(!expect_step(self,caller,owned_window,TRUE));
    pass("hover_target_changes_do_not_capture_mouse_or_block_body_follow");
    reset_owned();page=(void*)((uintptr_t)(owned_image+model.keyboard_rva)&~(uintptr_t)4095);
    REQUIRE(VirtualProtect(page,4096,PAGE_NOACCESS,&old));
    step_with_camera(self,caller,owned_window,FALSE);
    REQUIRE(step_calls==1 && follow_calls==0 && last_self==self);
    REQUIRE(VirtualProtect(page,4096,old,&old));
    REQUIRE(!unchanged_game());pass("runtime_unreadable_context_skips_without_game_writes");
    reset_owned();native_log=counting_log;InterlockedExchange(&seen_reasons,0);
    InterlockedExchange(&entry_logged,0);InterlockedExchange(&allow_logged,0);
    for(unsigned i=0;i<5;i++) {
        REQUIRE(!expect_step(self,caller,owned_window,TRUE));
        zh_camera_native_set(FALSE);REQUIRE(!expect_step(self,caller,owned_window,FALSE));
        zh_camera_native_set(TRUE);write_ptr(owned_image,model.keyboard_rva,0);
        REQUIRE(!expect_step(self,caller,owned_window,FALSE));
        write_ptr(owned_image,model.keyboard_rva,(uintptr_t)owned_image+0x510000);
    }
    REQUIRE(entry_logs==1 && reason_logs==3 && allow_logs==1);native_log=silent;
    pass("diagnostics_log_entry_each_reason_and_first_success_only_once");
    reset_owned();original_effect=effect_yaw;step_with_camera(self,caller,owned_window,FALSE);
    REQUIRE(step_calls==1 && follow_calls==0 && call_order==2);float original_yaw;
    memcpy(&original_yaw,owned_image+camera_at+0xb4,4);REQUIRE(original_yaw==23);
    pass("original_yaw_change_has_priority_without_custom_smoothing");
    reset_owned();original_effect=effect_null_yaw_priority;step_with_camera(self,caller,owned_window,FALSE);
    REQUIRE(step_calls==1 && follow_calls==0);REQUIRE(signbit(*(float*)(owned_image+camera_at+0xb0)));
    pass("original_yaw_bit_change_including_signed_zero_has_priority");
    reset_owned();original_effect=effect_body;step_with_camera(self,caller,owned_window,FALSE);
    REQUIRE(step_calls==1 && follow_calls==1 && call_order==21 && last_body[0]==-0.75f && last_body[2]==0.5f);
    pass("body_direction_is_refreshed_after_original_update");
    reset_owned();original_effect=effect_scene;step_with_camera(self,caller,owned_window,FALSE);
    REQUIRE(step_calls==1 && follow_calls==0);
    REQUIRE(!memcmp(owned_image+camera_at,baseline+camera_at,0x300));
    REQUIRE(!memcmp(owned_image+0x590000+0xb0,baseline+camera_at+0xb0,8));
    pass("original_scene_and_camera_change_never_writes_either_camera");
    reset_owned();original_effect=effect_no_player;step_with_camera(self,caller,owned_window,FALSE);
    REQUIRE(step_calls==1 && follow_calls==0);pass("player_removed_by_original_cancels_post_update");
    reset_owned();original_effect=effect_pause;step_with_camera(self,caller,owned_window,FALSE);
    REQUIRE(step_calls==1 && follow_calls==0);pass("pause_entered_during_original_cancels_post_update");
    reset_owned();owned_image[ui_at+0xac]=1;original_effect=effect_recover_pause;
    step_with_camera(self,caller,owned_window,FALSE);REQUIRE(step_calls==1 && follow_calls==0);
    original_effect=NULL;step_with_camera(self,caller,owned_window,FALSE);REQUIRE(step_calls==2 && follow_calls==1);
    pass("invalid_before_snapshot_skips_one_update_then_recovers");
    reset_owned();original_effect=effect_actor_exit;step_with_camera(self,caller,owned_window,FALSE);
    REQUIRE(step_calls==1 && follow_calls==0);pass("actor_early_exit_flags_are_rechecked_after_original");
    reset_owned();original_step=NULL;step_with_camera(self,caller,owned_window,FALSE);
    REQUIRE(step_calls==0 && follow_calls==0);pass("missing_original_procedure_never_runs_camera");
    reset_owned();DWORD exit_flag=0x800;memcpy(owned_image+actor_at+0xdf4,&exit_flag,4);
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));exit_flag=0;memcpy(owned_image+actor_at+0xdf4,&exit_flag,4);
    exit_flag=0x100;memcpy(owned_image+actor_at+0xdf8,&exit_flag,4);
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));pass("native_actor_disabled_early_exit_flags_skip_camera");
    reset_owned();write_ptr(owned_image,controller_at,(uintptr_t)owned_image+model.vmt_rva-8);
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));pass("ancestor_cell_mistaken_for_actual_vmt_is_rejected");
    reset_owned();write_ptr(owned_image,model.vmt_rva+0xf0,(uintptr_t)owned_image+model.functions[1].rva);
    REQUIRE(!expect_step(self,caller,owned_window,FALSE));pass("runtime_changed_behaviour_virtual_method_is_rejected");
    /* Real owned VMT+f0 dispatch through an actual 17-byte entry detour.
     * The original is our own procedure, including two selectable branches.
     * No recovered game body is called or embedded. */
    reset_owned();route_enabled=TRUE;native_foreground=foreground_mock;
    unsigned char detour[17];memset(detour,0x90,sizeof(detour));
    detour[0]=0xff;detour[1]=0x25;memset(detour+2,0,4);void *replacement=step_hook;memcpy(detour+6,&replacement,8);
    memcpy(owned_image+model.functions[0].rva,detour,sizeof(detour));
    REQUIRE(FlushInstructionCache(GetCurrentProcess(),owned_image+model.functions[0].rva,sizeof(detour)));
    uintptr_t vmt=0,method=0;memcpy(&vmt,owned_image+controller_at,8);memcpy(&method,(void*)(vmt+0xf0),8);
    ((NativeProcedure)method)(self);
    REQUIRE(step_calls==1 && normal_routes==1 && inner_routes==0 && follow_calls==1 && call_order==21);
    REQUIRE(last_camera==owned_image+camera_at);pass("owned_vmt_f0_dispatch_covers_normal_mode_early_return_without_inner_hook");
    step_calls=follow_calls=normal_routes=inner_routes=call_order=0;owned_image[actor_at+0x12fe]=1;
    ((NativeProcedure)method)(self);
    REQUIRE(step_calls==1 && normal_routes==0 && inner_routes==1 && follow_calls==1 && call_order==21);
    pass("owned_vmt_f0_dispatch_also_covers_the_alternate_inner_branch");
    step_calls=follow_calls=call_order=0;original_effect=effect_yaw;
    ((NativeProcedure)method)(self);REQUIRE(step_calls==1 && follow_calls==0 && call_order==2);
    pass("owned_vmt_dispatch_preserves_original_yaw_priority");
    step_calls=follow_calls=call_order=0;original_effect=effect_no_player;
    ((NativeProcedure)method)(self);REQUIRE(step_calls==1 && follow_calls==0);
    pass("owned_vmt_dispatch_handles_original_removing_player");
    reset_owned();
    printf("OWNED_CAMERA_NATIVE_CASES=%u\n",cases);return 0;
}
static int verify_game(const wchar_t *path) {
    HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    REQUIRE(file!=INVALID_HANDLE_VALUE);LARGE_INTEGER length;
    REQUIRE(GetFileSizeEx(file,&length) && length.QuadPart>0 && length.QuadPart<=64*1024*1024);
    DWORD size=(DWORD)length.QuadPart,got=0;unsigned char *data=malloc(size);REQUIRE(data);
    REQUIRE(ReadFile(file,data,size,&got,NULL) && got==size);CloseHandle(file);
    char hash[65];REQUIRE(sha256_hex(data,size,hash));
    REQUIRE(size>=sizeof(IMAGE_DOS_HEADER));IMAGE_DOS_HEADER *dos=(void*)data;
    REQUIRE(dos->e_magic==IMAGE_DOS_SIGNATURE && dos->e_lfanew>0 && (size_t)dos->e_lfanew<=size-sizeof(IMAGE_NT_HEADERS64));
    IMAGE_NT_HEADERS64 *nt=(void*)(data+dos->e_lfanew);
    REQUIRE(nt->Signature==IMAGE_NT_SIGNATURE && nt->FileHeader.Machine==IMAGE_FILE_MACHINE_AMD64 &&
            nt->OptionalHeader.Magic==IMAGE_NT_OPTIONAL_HDR64_MAGIC && nt->OptionalHeader.SizeOfImage<=64*1024*1024);
    size_t image_size=nt->OptionalHeader.SizeOfImage;REQUIRE(image_size>reviewed.player_rva+8);
    unsigned char *image=VirtualAlloc(NULL,image_size,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);REQUIRE(image);
    REQUIRE(nt->OptionalHeader.SizeOfHeaders<=size && nt->OptionalHeader.SizeOfHeaders<=image_size);
    memcpy(image,data,nt->OptionalHeader.SizeOfHeaders);
    IMAGE_SECTION_HEADER *section=IMAGE_FIRST_SECTION(nt);
    REQUIRE((unsigned char*)(section+nt->FileHeader.NumberOfSections)<=data+size);
    for(unsigned i=0;i<nt->FileHeader.NumberOfSections;i++) {
        size_t raw=section[i].SizeOfRawData,at=section[i].PointerToRawData,rva=section[i].VirtualAddress;
        REQUIRE(at<=size && raw<=size-at && rva<=image_size && raw<=image_size-rva);
        if(raw) memcpy(image+rva,data+at,raw);
    }
    /* Apply only the reviewed class-method relocation in this private map.
     * This emulates the loader; the original file and all IAT bytes stay read-only. */
    uintptr_t virtual_method=(uintptr_t)image+reviewed.functions[0].rva;
    memcpy(image+reviewed.vmt_rva+0xf0,&virtual_method,8);
    DWORD old;REQUIRE(VirtualProtect(image,nt->OptionalHeader.SizeOfHeaders,PAGE_READONLY,&old));
    for(unsigned i=0;i<nt->FileHeader.NumberOfSections;i++) {
        DWORD flags=section[i].Characteristics;size_t span=section[i].Misc.VirtualSize;
        if(span<section[i].SizeOfRawData) span=section[i].SizeOfRawData;
        REQUIRE(section[i].VirtualAddress<=image_size && span<=image_size-section[i].VirtualAddress);
        DWORD protection=flags&IMAGE_SCN_MEM_EXECUTE?(flags&IMAGE_SCN_MEM_WRITE?PAGE_EXECUTE_READWRITE:PAGE_EXECUTE_READ):
                         flags&IMAGE_SCN_MEM_WRITE?PAGE_READWRITE:PAGE_READONLY;
        if(span) REQUIRE(VirtualProtect(image+section[i].VirtualAddress,span,protection,&old));
    }
    unsigned char *copy=malloc(image_size);REQUIRE(copy);memcpy(copy,image,image_size);ZhCameraHookSpec spec;
    REQUIRE(zh_camera_native_prepare(image,hash,silent,&spec));
    REQUIRE(spec.rva==reviewed.functions[0].rva && spec.size==17 && !memcmp(copy,image,image_size));
    printf("REAL_GAME_READONLY_DETECTION_PASSED sha256=%s step=%x vmt_f0=%x yaw=%x no_iat_resolution_or_game_execution\n",
        hash,reviewed.functions[0].rva,reviewed.vmt_rva+0xf0,reviewed.functions[1].rva);
    free(copy);free(data);return 0;
}
int wmain(int argc,wchar_t **argv) {
    if(argc==3 && !wcscmp(argv[1],L"--game-exe")) return verify_game(argv[2]);
    REQUIRE(argc==1);return verify_owned();
}
