/* Included only in the shared compact translation unit. Keep the
 * instruction helpers in Thumb and select ARM for the register-heavy groups. */
#define SNESRECOMP_GATHER_ATTRIBUTES __attribute__((target("arm")))
#define SNESRECOMP_STATUS_ATTRIBUTES __attribute__((target("arm"), section(".itcm.status")))
