/**
 * @file    060_test_abi_sizes.h
 * @brief   Shared declaration of the old-layout proof of 060_test_abi_sizes.c
 *          (implemented in 060_test_abi_sizes_old.c, a separate translation
 *          unit that does not include the engine headers).
 *
 * @par Français
 *          Déclaration partagée de la preuve « ancienne disposition » de
 *          060_test_abi_sizes.c (unité de traduction séparée, sans les
 *          en-têtes du moteur).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_TEST_060_ABI_SIZES_H_
#define _INC_TEST_060_ABI_SIZES_H_

/**
 * @brief   Call the engine like a caller built against the v15 / v12 headers
 *          that passes the sizeof of its own (older) struct, and check that
 *          the engine refuses it and writes nothing.
 * @param   engine           A live engine (opaque here: the TU has no engine header).
 * @param   invalid_status   Numeric value of INVALID_PARAMETER_EXCEPTION.
 * @param   state_status     Numeric value of ENGINE_STATE_EXCEPTION.
 * @return  Number of failed checks (0 = pass); each failure is printed.
 *
 * @par Français
 *          Appelle le moteur comme un appelant compilé avec les en-têtes v15 /
 *          v12 et vérifie le refus sans écriture. Retourne le nombre d'échecs.
 */
int test_abi_old_layouts(void* engine, int invalid_status, int state_status);

#endif /* _INC_TEST_060_ABI_SIZES_H_ */
