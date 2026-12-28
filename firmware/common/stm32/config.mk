ENABLE_VIAL ?= 1
ENABLE_VIA ?= 0

ENABLE_VIAL_VAL := $(strip $(ENABLE_VIAL))
ENABLE_VIA_VAL := $(strip $(ENABLE_VIA))
ifneq ($(words $(ENABLE_VIAL_VAL)),1)
$(error Invalid ENABLE_VIAL='$(ENABLE_VIAL)'; expected 0 or 1 (e.g. ENABLE_VIAL=0 ENABLE_VIA=1))
endif
ifneq ($(filter $(ENABLE_VIAL_VAL),0 1),$(ENABLE_VIAL_VAL))
$(error Invalid ENABLE_VIAL='$(ENABLE_VIAL)'; expected 0 or 1 (e.g. ENABLE_VIAL=0 ENABLE_VIA=1))
endif
ifneq ($(words $(ENABLE_VIA_VAL)),1)
$(error Invalid ENABLE_VIA='$(ENABLE_VIA)'; expected 0 or 1 (e.g. ENABLE_VIAL=0 ENABLE_VIA=1))
endif
ifneq ($(filter $(ENABLE_VIA_VAL),0 1),$(ENABLE_VIA_VAL))
$(error Invalid ENABLE_VIA='$(ENABLE_VIA)'; expected 0 or 1 (e.g. ENABLE_VIAL=0 ENABLE_VIA=1))
endif
ifeq ($(ENABLE_VIAL_VAL),$(ENABLE_VIA_VAL))
$(error Select exactly one of ENABLE_VIAL or ENABLE_VIA (got ENABLE_VIAL=$(ENABLE_VIAL_VAL), ENABLE_VIA=$(ENABLE_VIA_VAL); for VIA use: make ENABLE_VIAL=0 ENABLE_VIA=1))
endif

CONFIGURATOR_NAME := $(if $(filter 1,$(ENABLE_VIA_VAL)),VIA,Vial)
TARGET_SUFFIX := $(if $(filter 1,$(ENABLE_VIA_VAL)),-via,)
CONFIGURATOR_TAG := vial$(ENABLE_VIAL_VAL)_via$(ENABLE_VIA_VAL)
CONFIGURATOR_CFLAGS := -DENABLE_VIAL=$(ENABLE_VIAL_VAL) -DENABLE_VIA=$(ENABLE_VIA_VAL)
