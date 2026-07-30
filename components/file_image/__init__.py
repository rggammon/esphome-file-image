from esphome import automation
import esphome.codegen as cg
from esphome.components import runtime_image
from esphome.components.image import CONF_TRANSPARENCY, add_metadata
import esphome.config_validation as cv
from esphome.const import CONF_BUFFER_SIZE, CONF_ID, CONF_ON_ERROR, CONF_TYPE
from esphome.types import ConfigType

AUTO_LOAD = ["runtime_image"]
CODEOWNERS = ["@rggammon"]
MULTI_CONF = True

CONF_PATH = "path"
CONF_ON_LOAD_FINISHED = "on_load_finished"
CONF_UPDATE = "update"

file_image_ns = cg.esphome_ns.namespace("file_image")

FileImage = file_image_ns.class_(
    "FileImage", cg.PollingComponent, runtime_image.RuntimeImage
)

# Actions
SetPathAction = file_image_ns.class_(
    "FileImageSetPathAction", automation.Action, cg.Parented.template(FileImage)
)
ReleaseImageAction = file_image_ns.class_(
    "FileImageReleaseAction", automation.Action, cg.Parented.template(FileImage)
)

CONFIG_SCHEMA = cv.All(
    runtime_image.runtime_image_schema(FileImage)
    .extend(
        {
            cv.Required(CONF_PATH): cv.string,
            cv.Optional(CONF_BUFFER_SIZE, default=8192): cv.int_range(256, 65536),
            cv.Optional(CONF_ON_LOAD_FINISHED): automation.validate_automation({}),
            cv.Optional(CONF_ON_ERROR): automation.validate_automation({}),
        }
    )
    .extend(cv.polling_component_schema("never")),
    runtime_image.validate_runtime_image_settings,
)

SET_PATH_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.use_id(FileImage),
        cv.Required(CONF_PATH): cv.templatable(cv.string),
        cv.Optional(CONF_UPDATE, default=True): cv.templatable(cv.boolean),
    }
)

RELEASE_IMAGE_SCHEMA = automation.maybe_simple_id(
    {
        cv.GenerateID(): cv.use_id(FileImage),
    }
)


@automation.register_action(
    "file_image.set_path", SetPathAction, SET_PATH_SCHEMA, synchronous=True
)
@automation.register_action(
    "file_image.release", ReleaseImageAction, RELEASE_IMAGE_SCHEMA, synchronous=True
)
async def file_image_action_to_code(config, action_id, template_arg, args):
    paren = await cg.get_variable(config[CONF_ID])
    var = cg.new_Pvariable(action_id, template_arg, paren)

    if CONF_PATH in config:
        template_ = await cg.templatable(config[CONF_PATH], args, cg.std_string)
        cg.add(var.set_path(template_))
    if CONF_UPDATE in config:
        template_ = await cg.templatable(config[CONF_UPDATE], args, cg.bool_)
        cg.add(var.set_update(template_))
    return var


_CALLBACK_AUTOMATIONS = (
    automation.CallbackAutomation(
        CONF_ON_LOAD_FINISHED, "add_on_load_finished_callback"
    ),
    automation.CallbackAutomation(CONF_ON_ERROR, "add_on_error_callback"),
)


async def to_code(config: ConfigType) -> None:
    settings = await runtime_image.process_runtime_image_config(config)
    add_metadata(
        config[CONF_ID],
        settings.width,
        settings.height,
        config[CONF_TYPE],
        config[CONF_TRANSPARENCY],
    )

    var = cg.new_Pvariable(
        config[CONF_ID],
        config[CONF_PATH],
        settings.width,
        settings.height,
        settings.format_enum,
        settings.image_type_enum,
        settings.transparent,
        settings.placeholder or cg.nullptr,
        config[CONF_BUFFER_SIZE],
        settings.byte_order_big_endian,
    )
    await cg.register_component(var, config)

    await automation.build_callback_automations(var, config, _CALLBACK_AUTOMATIONS)
