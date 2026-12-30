#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "QF/backtrace.h"
#include "QF/simd/types.h"
#include "QF/mathlib.h"
#include "QF/ecs.h"

enum test_components {
	test_a1,
	test_a2,
	test_a3,

	test_b1,
	test_b2,

	test_c1,

	test_num_components
};

#define make_ent(name) \
	uint32_t name = ECS_NewEntity (reg); \
	do { \
		const char *_n = #name; \
		Ent_SetComponent (name, ecs_name, reg, &_n); \
	} while (0)
#define entname(e) ({ \
		const char **_nc = Ent_SafeGetComponent (e, ecs_name, reg); \
		_nc ? *_nc : "nullent"; \
	})
#define prent(e) (Ent_Generation (e) >> ENT_IDBITS), (Ent_Index (e)), entname(e)
#define ENTFMT "%x.%05x(%s)"

static const component_t test_components[] = {
	[test_a1] = {
		.size = sizeof (uint32_t),
		.name = "a1",
	},
	[test_a2] = {
		.size = sizeof (uint32_t),
		.name = "a2",
	},
	[test_a3] = {
		.size = sizeof (uint32_t),
		.name = "a3",
	},

	[test_b1] = {
		.size = sizeof (uint32_t),
		.name = "b1",
	},
	[test_b2] = {
		.size = sizeof (uint32_t),
		.name = "b2",
	},

	[test_c1] = {
		.size = sizeof (uint32_t),
		.name = "c1",
	},
};

static bool
check_group (ecs_registry_t *reg, uint32_t gid,
			 ecs_grpcomp_t *grpcomp, uint32_t num_grpcomp, ecs_grpown_t type)
{
	auto g = &reg->groups;
	auto range = ecs_get_subpool_range (&g->groups, gid);
	ecs_grpcomp_t *gc = Component_Address (&ecs_group_components,
										   g->group_components.data,
										   range.start);
	uint32_t count = range.end - range.start;
	auto gtype = *(ecs_grpown_t *) ecs_get_component (gid, &g->group_type,
													  &ecs_group_type);
	printf ("group %d: %s%d"DFL" %s%s"DFL"\n", gid,
			count == num_grpcomp ? GRN : RED, count,
			type == gtype ? GRN : RED, ecs_group_type_names[gtype]);
	if (count != num_grpcomp) {
		return false;
	}
	bool ok = true;
	for (; count-- > 0; gc++, grpcomp++) {
		// group_components are expected to be in the order specified when
		// the group is defined as this will affect the order of component
		// pointers when fetching a group SOA
		const char *name = reg->components.a[gc->component].name;
		auto subpool = &reg->subpools[gc->component];
		bool match = gc->component == grpcomp->component
					&& gc->rangeid == grpcomp->rangeid;
		bool valid = true;
		uint32_t reverse_id = nullent;
		if (gc->rangeid != nullent) {
			auto ind = subpool->sorted[gc->rangeid];
			reverse_id = subpool->dense[ind];
		}
		valid = reverse_id == gc->rangeid;
		printf ("%s%d %s %d"DFL" %d %s%d"DFL"\n", match ? GRN : RED,
				gc->component, name, gc->rangeid,
				gc->rangeid != nullent ? subpool->sorted[gc->rangeid]
									   : nullent,
				valid ? GRN : RED, reverse_id);
		ok &= match & valid;
	}
	printf ("\n");
	return ok;
}

static bool
check_component_groups (ecs_registry_t *reg, uint32_t comp,
						uint32_t *groups, uint32_t num_groups)
{
	auto g = &reg->groups;
	auto range = ecs_get_subpool_range (&g->components, comp);
	uint32_t *gid = Component_Address (&ecs_component_groups,
									   g->component_groups.data,
									   range.start);
	const char *name = reg->components.a[comp].name;
	uint32_t count = range.end - range.start;
	printf ("component: %s%d %s %d"DFL":", count == num_groups ? GRN : RED,
			comp, name, count);
	if (count != num_groups) {
		printf ("\n");
		return false;
	}
	bool ok = true;
	if (count) {
		for (; count-- > 0; gid++, groups++) {
			bool match = *gid == *groups;
			printf (" %s%d" DFL, match ? GRN : RED, *gid);
			ok &= match;
		}
	}
	printf ("\n");
	return ok;
}

static bool
check_group_ents (ecs_registry_t *reg, uint32_t gid, uint32_t num_ents)
{
	auto g = &reg->groups;
	bool ok = true;
	auto gtype = *(ecs_grpown_t *) ecs_get_component (gid, &g->group_type,
													  &ecs_group_type);
	auto range = ecs_get_subpool_range (&g->groups, gid);
	ecs_grpcomp_t *gc = Component_Address (&ecs_group_components,
										   g->group_components.data,
										   range.start);
	uint32_t cmp_count = range.end - range.start;
	if (gtype == ecs_nonown) {
		auto nid = *(uint32_t *) ecs_get_component (gid, &g->nonown_ranges,
													&ecs_group_nonown_range);
		auto ent_range = ecs_get_subpool_range (&g->nonown_groups, nid);
		uint32_t ent_count = ent_range.end - ent_range.start;
		printf ("non-owning: %s%d"DFL"\n",
				ent_count == num_ents ? GRN : RED, ent_count);
		ok &= ent_count == num_ents;
		uint32_t *ent = Component_Address (&ecs_group_nonown_entity,
										   g->nonown_entities.data,
										   ent_range.start);
		for (; ent_count-- > 0; ent++) {
			bool complete = true;
			for (uint32_t i = 0; i < cmp_count; i++) {
				uint32_t cmp = gc[i].component;
				complete &= Ent_HasComponent (*ent, cmp, reg);
			}
			printf (" "ENTFMT": %s", prent (*ent), complete ? GRN : RED);
			for (uint32_t i = 0; i < cmp_count; i++) {
				uint32_t cmp = gc[i].component;
				if (Ent_HasComponent (*ent, cmp, reg)) {
					printf (" %d(%s)", cmp, reg->components.a[cmp].name);
				}
			}
			printf (DFL"\n");
		}
	} else {
		uint32_t *ents = nullptr;
		for (uint32_t i = 0; i < cmp_count; i++, gc++) {
			auto pool = &reg->comp_pools[gc->component];
			auto subpool = &reg->subpools[gc->component];
			if (gc->rangeid != nullent) {
				auto crange = ecs_get_subpool_range (subpool, gc->rangeid);
				uint32_t count = crange.end - crange.start;
				if (!ents) {
					ents = pool->dense + crange.start;
				}
				// all components in a group must have the same number of
				// entities in the group's subpool range
				bool same_count = count == num_ents;
				bool same_ents = false;
				auto dense = pool->dense + crange.start;
				if (same_count) {
					same_ents = memcmp (ents, dense,
										sizeof (uint32_t[count])) == 0;
				}
				const char *name = reg->components.a[gc->component].name;
				printf ("%d %s %d: %s%d"DFL, gc->component, name, gc->rangeid,
						same_count ? GRN : RED, count);
				if (count) {
					printf ("%s", same_ents ? GRN : RED);
					for (; count-- > 0; dense++) {
						printf (" "ENTFMT, prent (*dense));
					}
				}
				printf (DFL"\n");
				ok &= same_count & same_ents;
			}
		}
		printf ("\n");
	}
	return ok;
}

static ecs_compgrplist_t
get_nonown_entlist (uint32_t gid, ecs_registry_t *reg)
{
	auto g = &reg->groups;
	auto c = &ecs_group_nonown_entity;
	auto nid = *(uint32_t *) ecs_get_component (gid, &g->nonown_ranges,
												&ecs_group_nonown_range);
	auto range = ecs_get_subpool_range (&g->nonown_groups, nid);
	ecs_compgrplist_t ent_list = {
		.grp = Component_Address (c, g->nonown_entities.data, range.start),
		.count = range.end - range.start,
	};
	return ent_list;
}

static bool
check_ent_groups (ecs_registry_t *reg, uint32_t ent)
{
	bool ok = true;
	uint32_t num_groups = reg->groups.groups.num_ranges;

	// groups the entity is in via checking for components
	set_t ent_groups = SET_STATIC_INIT (num_groups, alloca);
	set_empty (&ent_groups);

	// groups the entity is in according to the component pool
	set_t cmp_groups = SET_STATIC_INIT (num_groups, alloca);
	set_empty (&cmp_groups);

	set_t done_groups = SET_STATIC_INIT (num_groups, alloca);
	set_empty (&done_groups);

	auto g = &reg->groups;
	for (auto ci = set_first (&g->grouped_components); ci; ci = set_next (ci)) {
		uint32_t comp = ci->element;

		if (!Ent_HasComponent (ent, comp, reg)) {
			continue;
		}
		auto pool = &reg->comp_pools[comp];
		auto subpool = &reg->subpools[comp];
		uint32_t ind = pool->sparse[Ent_Index (ent)];

		uint32_t rind = subpool->num_ranges - subpool->available;
		uint32_t rangeind = rind;
		if (rind && ind < subpool->ranges[rind - 1]) {
			rind = ecs_get_subpool_rind (subpool, ind);
		}
		auto cg_list = ecs_get_compgrplist (comp, reg);
		printf ("comp: %d rind: %d/%d\n", comp, rind, rangeind);
		for (uint32_t i = rind; i < cg_list.count && i < rangeind; i++) {
			set_add (&cmp_groups, cg_list.grp[i]);
		}
		for (uint32_t gid = 0; gid < num_groups; gid++) {
			if (ecs_get_group_type (gid, reg) != ecs_nonown) {
				continue;
			}
			auto ent_list = get_nonown_entlist (gid, reg);
			for (uint32_t i = 0; i < ent_list.count; i++) {
				if (ent_list.grp[i] == ent) {
					set_add (&cmp_groups, gid);
					break;
				}
			}
		}
		if (rind > rangeind) {
			ok = false;
		}

		for (uint32_t i = 0; i < cg_list.count; i++) {
			if (set_is_member (&done_groups, cg_list.grp[i])) {
				continue;
			}
			set_add (&done_groups, cg_list.grp[i]);

			if (ecs_ent_in_group (reg, cg_list.grp[i], ent)) {
				set_add (&ent_groups, cg_list.grp[i]);
			}
		}
	}
	ok &= set_is_equivalent (&ent_groups, &cmp_groups);
	printf ("\n");
	printf ("ent:"ENTFMT": %s%s"DFL"\n", prent (ent), ok ? GRN : RED,
			set_as_string (&ent_groups));
	printf ("cmp:"ENTFMT": %s%s"DFL"\n", prent (ent), ok ? GRN : RED,
			set_as_string (&cmp_groups));
	printf ("\n");
	return ok;
}

int
main (int argc, char **argv)
{
	BT_Init (argv[0]);
	ecs_registry_t *reg = ECS_NewRegistry ("groups");
	uint32_t base = ECS_RegisterComponents (reg, test_components,
											test_num_components);
	ECS_CreateComponentPools (reg);

	printf (ONG "setup"DFL": %u\n", base);
	uint32_t g1 = ECS_DefineGroup (reg, (uint32_t[]) {
			base + test_a1,
			base + test_a2,
		}, 2, ecs_fullown);
	uint32_t g2 = ECS_DefineGroup (reg, (uint32_t[]) {
			base + test_a1,
			base + test_a2,
			base + test_a3,
		}, 3, ecs_fullown);
	uint32_t g3 = ECS_DefineGroup (reg, (uint32_t[]) {
			base + test_a1,
			base + test_c1,
		}, 2, ecs_partown);
	uint32_t g4 = ECS_DefineGroup (reg, (uint32_t[]) {
			base + test_b1,
			base + test_b2,
		}, 2, ecs_fullown);
	uint32_t g5 = ECS_DefineGroup (reg, (uint32_t[]) {
			base + test_a1,
			base + test_b1,
			base + test_c1,
		}, 3, ecs_fullown);

	ECS_SortGroups (reg);

	ecs_grpcomp_t g1_grpcomps[] = {
		{ base + test_a1, 0 },
		{ base + test_a2, 0 },
	};
	ecs_grpcomp_t g2_grpcomps[] = {
		{ base + test_a1, 1 },
		{ base + test_a2, 1 },
		{ base + test_a3, 0 },
	};
	ecs_grpcomp_t g3_grpcomps[] = {
		{ base + test_a1, nullent },
		{ base + test_c1, 0 },
	};
	ecs_grpcomp_t g4_grpcomps[] = {
		{ base + test_b1, 0 },
		{ base + test_b2, 0 },
	};
	ecs_grpcomp_t g5_grpcomps[] = {
		{ base + test_a1, nullent },
		{ base + test_b1, nullent },
		{ base + test_c1, nullent },
	};
	bool ok = true;
#define grp(g) g, g##_grpcomps, countof (g##_grpcomps)
	ok &= check_group (reg, grp (g1), ecs_fullown);
	ok &= check_group (reg, grp (g2), ecs_fullown);
	ok &= check_group (reg, grp (g3), ecs_partown);
	ok &= check_group (reg, grp (g4), ecs_fullown);
	ok &= check_group (reg, grp (g5), ecs_nonown);

	uint32_t *comp_groups[] = {
		(uint32_t []) {1, 0, 2, 4},
		(uint32_t []) {1, 0},
		(uint32_t []) {1},
		(uint32_t []) {3, 4},
		(uint32_t []) {3},
		(uint32_t []) {2, 4},
	};
	uint32_t comp_group_counts[] = { 4, 2, 1, 2, 1, 2 };
	for (uint32_t i = 0; i < reg->components.size; i++) {
		uint32_t *cg = i < base ? nullptr : comp_groups[i - base];
		uint32_t cgc = i < base ? 0 : comp_group_counts[i - base];
		ok &= check_component_groups (reg, i, cg, cgc);
	}
	printf ("\n");

	auto g = &reg->groups;
	auto comp_set = set_new ();
	// all the test components must be in the grouped_components set, but
	// no other components
	set_add_range (comp_set, base, test_num_components);
	bool eq = set_is_equivalent (comp_set, &g->grouped_components);
	printf ("%s%s"DFL"\n\n", eq ? GRN : RED,
			set_as_string (&g->grouped_components));
	ok &= eq;

	make_ent(ent1);
	make_ent(ent2);
	make_ent(ent3);
	make_ent(ent4);
	make_ent(ent5);
	make_ent(ent6);
	make_ent(ent7);
	make_ent(ent8);
	make_ent(ent9);

	Ent_AddGroup (ent1, g1, reg);
	Ent_AddGroup (ent2, g2, reg);
	Ent_AddGroup (ent1, g4, reg);
	Ent_SetComponent (ent3, base + test_a1, reg, nullptr);
	Ent_AddGroup (ent3, g3, reg);

	Ent_SetComponent (ent4, base + test_a1, reg, nullptr);
	Ent_SetComponent (ent4, base + test_c1, reg, nullptr);

	Ent_SetComponent (ent5, base + test_a1, reg, nullptr);
	Ent_SetComponent (ent5, base + test_b1, reg, nullptr);
	Ent_SetComponent (ent5, base + test_c1, reg, nullptr);

	Ent_SetComponent (ent6, base + test_a1, reg, nullptr);
	Ent_SetComponent (ent6, base + test_b1, reg, nullptr);
	Ent_SetComponent (ent6, base + test_c1, reg, nullptr);

	ok &= check_group_ents (reg, g1, 1);
	ok &= check_group_ents (reg, g2, 1);
	ok &= check_group_ents (reg, g3, 4);//g5 includes g3!!
	ok &= check_group_ents (reg, g4, 1);
	ok &= check_group_ents (reg, g5, 2);

	printf (ONG "all components on ent7"DFL" "ENTFMT"\n", prent (ent7));
	Ent_SetComponent (ent7, base + test_a1, reg, nullptr);
	Ent_SetComponent (ent7, base + test_a2, reg, nullptr);
	Ent_SetComponent (ent7, base + test_a3, reg, nullptr);
	Ent_SetComponent (ent7, base + test_b1, reg, nullptr);
	Ent_SetComponent (ent7, base + test_b2, reg, nullptr);
	Ent_SetComponent (ent7, base + test_c1, reg, nullptr);

	ok &= check_group_ents (reg, g1, 1);
	ok &= check_group_ents (reg, g2, 2);
	ok &= check_group_ents (reg, g3, 5);//g5 includes g3!!
	ok &= check_group_ents (reg, g4, 2);
	ok &= check_group_ents (reg, g5, 3);

	ok &= check_ent_groups (reg, ent1);
	ok &= check_ent_groups (reg, ent2);
	ok &= check_ent_groups (reg, ent3);
	ok &= check_ent_groups (reg, ent4);
	ok &= check_ent_groups (reg, ent5);
	ok &= check_ent_groups (reg, ent6);
	ok &= check_ent_groups (reg, ent7);
	ok &= check_ent_groups (reg, ent8);
	ok &= check_ent_groups (reg, ent9);

	printf (ONG "all components on ent8"DFL" "ENTFMT"\n", prent (ent8));
	Ent_SetComponent (ent8, base + test_c1, reg, nullptr);
	Ent_SetComponent (ent8, base + test_b2, reg, nullptr);
	Ent_SetComponent (ent8, base + test_b1, reg, nullptr);
	Ent_SetComponent (ent8, base + test_a3, reg, nullptr);
	Ent_SetComponent (ent8, base + test_a2, reg, nullptr);
	Ent_SetComponent (ent8, base + test_a1, reg, nullptr);

	ok &= check_group_ents (reg, g1, 1);
	ok &= check_group_ents (reg, g2, 3);
	ok &= check_group_ents (reg, g3, 6);//g5 includes g3!!
	ok &= check_group_ents (reg, g4, 3);
	ok &= check_group_ents (reg, g5, 4);
	ok &= check_ent_groups (reg, ent8);

	printf (ONG "some groups on ent9"DFL" "ENTFMT"\n", prent (ent9));
	Ent_SetComponent (ent9, base + test_b2, reg, nullptr);
	Ent_SetComponent (ent9, base + test_b1, reg, nullptr);
	Ent_SetComponent (ent9, base + test_a2, reg, nullptr);
	Ent_SetComponent (ent9, base + test_a1, reg, nullptr);

	ok &= check_group_ents (reg, g1, 2);
	ok &= check_group_ents (reg, g2, 3);
	ok &= check_group_ents (reg, g3, 6);//g5 includes g3!!
	ok &= check_group_ents (reg, g4, 4);
	ok &= check_group_ents (reg, g5, 4);
	ok &= check_ent_groups (reg, ent9);

	printf (ONG "remove a1 from ent9"DFL" "ENTFMT"\n", prent (ent9));
	Ent_RemoveComponent (ent9, base + test_a1, reg);

	ok &= check_group_ents (reg, g1, 1);
	ok &= check_group_ents (reg, g2, 3);
	ok &= check_group_ents (reg, g3, 6);//g5 includes g3!!
	ok &= check_group_ents (reg, g4, 4);
	ok &= check_group_ents (reg, g5, 4);
	ok &= check_ent_groups (reg, ent9);

	printf (ONG "remove a3 from ent2"DFL" "ENTFMT"\n", prent (ent2));
	Ent_RemoveComponent (ent2, base + test_a3, reg);

	ok &= check_group_ents (reg, g1, 2);//ent2 moved to g1
	ok &= check_group_ents (reg, g2, 2);
	ok &= check_group_ents (reg, g3, 6);//g5 includes g3!!
	ok &= check_group_ents (reg, g4, 4);
	ok &= check_group_ents (reg, g5, 4);
	ok &= check_ent_groups (reg, ent2);

	printf (ONG "remove b1 from ent5"DFL" "ENTFMT"\n", prent (ent5));
	Ent_RemoveComponent (ent5, base + test_b1, reg);

	ok &= check_group_ents (reg, g1, 2);
	ok &= check_group_ents (reg, g2, 2);
	ok &= check_group_ents (reg, g3, 6);
	ok &= check_group_ents (reg, g4, 4);
	ok &= check_group_ents (reg, g5, 3);
	ok &= check_ent_groups (reg, ent5);

	printf (ONG "remove a1 from ent6"DFL" "ENTFMT"\n", prent (ent6));
	Ent_RemoveComponent (ent6, base + test_a1, reg);

	ok &= check_group_ents (reg, g1, 2);
	ok &= check_group_ents (reg, g2, 2);
	ok &= check_group_ents (reg, g3, 5);
	ok &= check_group_ents (reg, g4, 4);
	ok &= check_group_ents (reg, g5, 2);
	ok &= check_ent_groups (reg, ent6);
	//ECS_PrintEntity (reg, ent6);
	//ECS_PrintRegistry (reg);

	printf (ONG "remove c1 from ent4"DFL" "ENTFMT"\n", prent (ent4));
	Ent_RemoveComponent (ent4, base + test_c1, reg);

	ok &= check_group_ents (reg, g1, 2);
	ok &= check_group_ents (reg, g2, 2);
	ok &= check_group_ents (reg, g3, 4);
	ok &= check_group_ents (reg, g4, 4);
	ok &= check_group_ents (reg, g5, 2);
	ok &= check_ent_groups (reg, ent4);

	printf (ONG "remove b2 from ent7"DFL" "ENTFMT"\n", prent (ent7));
	Ent_RemoveComponent (ent7, base + test_b2, reg);

	ok &= check_group_ents (reg, g1, 2);
	ok &= check_group_ents (reg, g2, 2);
	ok &= check_group_ents (reg, g3, 4);
	ok &= check_group_ents (reg, g4, 3);
	ok &= check_group_ents (reg, g5, 2);
	ok &= check_ent_groups (reg, ent7);

	//ECS_PrintEntity (reg, ent1);
	//ECS_PrintEntity (reg, ent2);
	//ECS_PrintEntity (reg, ent3);
	//ECS_PrintEntity (reg, ent4);

	//ECS_PrintRegistry (reg);
	ECS_DelRegistry (reg);
	Sys_Shutdown ();
	return !ok;
}
