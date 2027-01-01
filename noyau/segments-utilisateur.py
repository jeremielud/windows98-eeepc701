# Applique la rustine : pmap_exec_fixup ne touche pas au CS d'un programme qui exécute dans sa propre LDT.
import sys
p=sys.argv[1]; s=open(p).read()
a="	vaddr_t va = 0;\n\n	vm_map_lock_read(map);\n	for (ent = (&map->header)->next"
b="""	vaddr_t va = 0;

	/*
	 * Code in a segment of the program's own (i386_set_ldt) does not
	 * depend on the limit of the flat segments, and the program needs
	 * the selector in the frame of its signal.
	 */
	if (ISLDT(tf->tf_cs) && IDXSEL(tf->tf_cs) >= NLDT)
		return 0;

	vm_map_lock_read(map);
	for (ent = (&map->header)->next"""
assert s.count(a)==1; open(p,'w').write(s.replace(a,b))
